# Stack-Traces und Abstürze

Eine Ausnahme trägt den Stack ihrer Wurfstelle: `e.StackTrace`, `e.Frames` und die Meldung einer unbehandelten Ausnahme zeigen ihn. Dieses Dokument beschreibt, was ein Trace enthält, wo er
entsteht, was er kostet und wie Speichermangel, Stack-Überlauf und Abstürze enden. Die Sicht der Sprache steht in [Exceptions](../language/14-exceptions.md). Die Nummern der Abschnitte stehen in Kommentaren
des Codes; sie bleiben.

## 1. Der Gedanke

Ein `catch` läuft in beiden Engines **auf der Wurfstelle** (für `resume`), und eine unbehandelte Ausnahme beendet das Programm dort, ohne abzurollen. Beim `throw` ist der ganze Stack also noch da: dort wird der
Trace genommen, an einer Stelle der Laufzeit (`throwValueR`).

Ihn erst beim Abrollen zu sammeln geht nicht: ein passender `catch` läuft, bevor etwas abgerollt ist, eine unbehandelte Ausnahme rollt gar nicht ab, und ein Programm ohne `try` hat keine Prüfungen dafür.

| Weg | woher die Frames kommen | woher die Zeile kommt |
|---|---|---|
| VM | ihre eigenen Frames (`VmFrame`) | die Zeilentabelle der Funktion |
| nativ | ein kleiner Frame je fire-Funktion auf dem C-Stack (`FireTFrame`) | der Code schreibt sie in den Frame, wo eine Zeile beginnt |

## 2. Was der Benutzer sieht

### Das Format

```
Unhandled exception of type 'NotFound': not found: b
   at Store.Find (main.fire:16)
   at Store.Lookup (main.fire:21)
   at <main> (main.fire:30)
```

* Die erste Zeile nennt Klasse und Text, darunter steht ein Frame je Zeile, der innerste zuerst.
* **Funktion**: `Klasse.Methode`, `Klasse.construct`, `Klasse.destruct`, `<main>`, `<fire>` (der Rumpf eines `fire`-Blocks), `<lambda>`. Generische Methoden stehen ohne Typargumente da (`List.Add`): die VM kennt die Spezialisierung nicht
  in jedem Fall, und der Trace muss in beiden Engines gleich sein.
* **Ort**: `(datei:zeile)`. Die Datei ist relativ zum Ordner der ersten Quelle, damit der Trace auf jeder Maschine gleich aussieht; eine Bibliothek des Projekts hat ihren Namen davor (`Lib:util.fire`), eine Quelle ohne Datei heißt `fire:source/N`.
  Code des Preludes und der Packages in fire ist `(prelude)` ohne Zeile. Nach einem `#include` zählt die Zeile der eigenen Datei ([FORGE_C.md](FORGE_C.md#zeilen-nach-include)).
* **Tiefe**: höchstens 64 Frames; bei mehr die innersten 48, eine Zeile `   ... 1234 more frames ...` und die äußersten 16.
* **Ohne Zeilen** (`#stacktrace calls`): `   at Store.Find (main.fire)`.
* **Ein Native, das zurückruft**: `   at __GRPHWinTick (native)`; in `e.Frames` ist die Datei `"(native)"`, die Zeile 0.
* **Beim Eintritt**: wirft eine Methode, bevor ihre erste Zeile läuft (die Prüfung eines Parameters), steht `   at Runner.Execute (entry) (main.fire:3)` da, mit der Zeile ihrer ersten Anweisung. In der Laufzeit ist die Zeile so eines Frames negativ.
* **Ohne Trace** (`#stacktrace off`): nur die erste Zeile.

### Die Sprache

```fire fragment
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

| Mitglied | Bedeutung |
|---|---|
| `e.StackTrace` | der Trace als Text, ohne Kopfzeile und ohne letzten Zeilenumbruch; `""`, wenn die Ausnahme nie geworfen wurde oder das Programm keine Traces hat |
| `e.Frames` | dieselben Frames als `StackFrame[]`; sonst `[]` |
| `StackFrame` | eine `frozen`-Klasse der Prelude: `function`, `file` (der Name aus dem Trace, kein voller Pfad; `""` für die Prelude), `line` (0: unbekannt) |
| `e.ToString()`, `print(e)` | `Klasse: Text`, ohne Trace - eine Ausgabe, die ein Test vergleicht, soll sich nicht mit der Zeile ändern |

`StackTrace` und `Frames` sind keine Felder: Reflection, JSON und der Vergleich von frozen Objekten sehen sie nicht.

### Wo er erscheint

| Ort | Was |
|---|---|
| unbehandelt | stderr: Kopfzeile und Trace, Exitcode 1; in einem Thread ohne `catch threads` dazu der Abschnitt des Threads ([4](#4-wo-der-trace-entsteht)) |
| `forge test` | unter der Meldung eines gescheiterten Tests; die Frames von `Assert` und des Test-Treibers fehlen |
| spark | im Dialog einer unbehandelten Ausnahme, im Output-Panel und im Test-Explorer; ein Doppelklick auf eine Zeile springt an ihre Stelle |

## 3. Der Trace in der Laufzeit

Ein Trace (`FireTrace` in `fire_rt.h`) ist eine unveränderliche Liste von Paaren aus Funktion und Zeile. Die Funktion ist ein Zeiger auf `FireFnInfo { name, file }`: nativ statische Daten im Modul der Funktion, in der VM beim Laden gebaut.
Der Wurf kopiert nur die Paare; Text entsteht erst, wenn jemand ihn liest.

Er hängt am Objekt der Ausnahme (`ObjExt.trace`) und wird gezählt: eine Kopie der Ausnahme - `taking`, die Grenze eines Threads, ein Wert in einem Kanal - teilt ihn. Gesetzt wird er beim **ersten** `throw` eines Objekts, bevor ein Handler
gesucht wird, auch für die Ausnahmen der Laufzeit. Hat das Objekt schon einen, bleibt er.

## 4. Wo der Trace entsteht

| Fall | Was der Trace zeigt |
|---|---|
| `throw new X()` | die Wurfstelle bis zum Anfang des Threads (des Programms: `<main>`) |
| ein Fehler der Laufzeit | dasselbe; oben steht die Zeile der Anweisung, nicht eine Funktion der Laufzeit |
| `catch (e) { throw e }` | der **ursprüngliche** Trace. Wer einen neuen will, wirft eine neue Ausnahme |
| ein `finally` dazwischen, `resume` | unverändert |
| ein `throw` in einem `catch`-Block | der Stack ab der Funktion mit dem `catch`, nicht die Frames der ersten Wurfstelle, über denen der Block läuft |
| Destruktor, Getter, Operator, `ToString()` | gewöhnliche Frames |
| ein Native ruft ein Lambda zurück, während das Programm auf das Native wartet | die Frames des Lambdas, ein Frame des Natives, dann der fire-Code, der es rief |
| ein Rückruf, auf den niemand wartet (ein fremder Thread, ein Dienst am sicheren Punkt) | beginnt am Lambda, ohne Frame eines Natives |
| `fire`, ein Job von `fire global`, unbehandelt | die Frames des Threads und die Zeile `   in thread 'Fire #1', started at main.fire:40`. Der Ort ist eine Konstante, die der Start mitgibt; ein Trace des Erzeugers kostete bei jedem Start |
| `await M()`, `await [ ... ]`, `await actor.M()`, `Completion.Wait()` | der Trace aus dem Task, dann `   --- awaited at ---` und der Stack des Wartenden; höchstens 4 Abschnitte. Bei `await [ ... ]` endet der erste am Lambda des Aufrufs |
| Abbruch, `until` | die Stelle, an der der Task den Abbruch bemerkt |
| Bibliotheken und Plugins | ihre Frames wie die des Programms |

## 5. Kosten im nativen Build, gemessen

**Warum eigene Frames und nicht das Abwickeln des C-Stacks** (`backtrace()`, libunwind, DbgHelp): das kostet zwar beim Aufruf nichts, geht aber nicht überall - nicht mit tcc (kein `.eh_frame`), nicht mit Open Watcom, nicht in wasm, auf dem ESP32 nur als Adressen.
Zeilen gibt es nur über DWARF, nach dem Einbetten nicht mehr die der VM, und ein Wurf kostet das 15-fache. Die Frames sind reines C, gehen auf jedem Ziel und geben genau die Zeilen der VM.

Gemessen an den neun Programmen von `tests/bench` mit rund 50-mal größeren Zählern und drei weiteren, Release, `--stacktrace lines` gegen `off`, gcc 13 `-O2` und tcc 0.9.27, Linux x64. Zeit: das Minimum von 7 verschränkten Läufen auf einer
belasteten Maschine (sie schwankt um einige Prozent); Instruktionen mit callgrind.

| Programm | gcc Zeit | gcc Instruktionen | tcc Zeit |
|---|---:|---:|---:|
| alloc | +1,5 % | +1,6 % | -1,2 % |
| array | +2,8 % | +2,7 % | +0,8 % |
| fib | +2,3 % | ±0 % (kein Frame) | ±0 % |
| float | -0,5 % | ±0 % | -1,5 % |
| lambda | -1,5 % | +5,8 % | +2,0 % |
| list | +1,1 % | +4,3 % | -1,2 % |
| loop | +0,7 % | ±0 % | +2,5 % |
| method | +6,6 % | +14,2 % | -1,0 % |
| string | +8,3 % | +2,4 % | -3,0 % |
| **Mittel der neun** | **+2,4 %** | **+3,4 %** | **-0,3 %** |
| virtuelle Methoden, `foreach` | +2,4 % | +5,6 % | -0,2 % |
| `Dictionary<string, int>` | +6,7 % | +2,9 % | +2,3 % |
| Quicksort mit Rekursion | +1,9 % | +3,5 % | +2,7 % |

* Ohne die Regel "kein Frame, wo nichts werfen kann" ([7](#7-empfehlung-je-modus-und-die-direktive)) brauchte `fib` dreimal so viele Instruktionen: der Frame verhindert, dass gcc die Rekursion umbaut.
* Die Zeilen allein kosten rund 0,6 Prozentpunkte. Ein Frame ohne Zeilen (`calls`) lohnt sich deshalb nur, wo Code knapp ist.
* Mit Threads liegt der Zeiger auf den obersten Frame im Zustand des Tasks: im Mittel +3,7 % Instruktionen, einzelne Programme bis +29 % (eine obere Grenze: die meisten Funktionen holen den Zustand ohnehin).
* Code: +4 bis 8 %. Ein Wurf aus 20 Ebenen kostet mit Trace rund doppelt so viele Instruktionen wie ohne; wer in einer Schleife wirft, schaltet `#stacktrace off`.

## 6. Was welches Ziel kann

Traces gehen auf jedem Ziel, auf dem ein Programm läuft: Desktop mit gcc, clang, MSVC und tcc, wasm, ESP32, FreeRTOS, DOS und 16-Bit-Windows. Auf den kleinen Zielen kosten sie Stack (6 bis 8 Bytes je Aufruf) und Code; dort ist `calls` oder `off` der Ausweg.
Dieselbe Frage bei den Wächtern beantwortet [14](#14-die-wächter-speicher-stack-absturz).

## 7. Empfehlung je Modus und die Direktive

| Modus | Vorgabe |
|---|---|
| Debug | immer mit Zeilen; die Einstellung gilt dort nicht |
| Release | mit Zeilen (`lines`): der Trace soll da sein, wo der Fehler beim Benutzer passiert |
| Performance | aus (`off`): wer Performance wählt, zahlt nichts, was er nicht verlangt |

`#stacktrace off | calls | lines` gilt für das ganze Programm. Es gewinnt das Erste in dieser Reihenfolge: `--stacktrace` auf der Befehlszeile, die letzte Direktive in der Quelle, `"stackTrace"` im Projekt, `"stackTrace"` des Ziels in `fire.native.json`,
die Vorgabe des Modus.

Die VM hat ihre Frames ohnehin; sie zeigt nach derselben Einstellung, damit beide Engines dasselbe drucken.

**Kein Frame, wo nichts werfen kann**: eine Funktion, deren C nichts ruft, das werfen kann, und nur solche Funktionen aufruft, bekommt keinen - aus ihr kommt nie ein Trace.

## 8. Die VM

`native/vm/vm_trace.c` liest beim Wurf die Frames von oben nach unten; von einem `catch`-Frame springt es zur Funktion mit dem `try`. Ruft ein Native ein Lambda zurück, merkt sich `vmPkgCall` das Native, und sein Frame steht unter dem des Lambdas.

Die Programmdatei nennt hinter ihren Quellen (Flag 4) die Einstellung und den Namen jeder Quelle, nicht bei `off`. Ein gepacktes Programm behält seine Zeilentabellen außer bei `off` - auch bei `calls`: ohne sie kennt ein Frame seine Datei nicht.

## 10. Tests

`tests/cases/trace` in VM und nativ, in Release und Performance; dazu jeder Fall mit einer Datei `.unhandled` (die ganze Ausgabe auf stderr). Traces durch Bibliotheken prüft `tests/linkage`.

## 12. Offen

* Die Kosten auf den kleinen Zielen (Open Watcom) sind nicht gemessen.
* Exitcode 70 kann ein Programm auch mit `terminate(70)` haben; einen Absturz erkennt man nur an Code und Zeile zusammen.
* Auf dem PC wird eine angemeldete `OutOfMemoryException` an einem Funktionseintritt, am Rücksprung einer Schleife, die Speicher anfordert, oder am Ende eines `try`-Blocks geworfen; gerader Code der obersten Ebene ohne beides läuft bis dahin weiter.

<a id="13-stand"></a>

## 13. Der native Build im Einzelnen

(`native/forge/gen/trace.c`, `fire_rt.h`)

* **Der Frame**: `FireTFrame { prev; fn; line }` auf dem C-Stack, der oberste in `g_traceTop` (ein Wert des Strangs). `FIRE_TF_ENTER` legt ihn auf, jedes `return` nimmt ihn ab. Einen Wert, der noch etwas aufruft, berechnet das `return` vorher, damit der Aufruf den Frame noch unter sich hat.
* **Zeilen**: `TF.line = 12;`, wo ein Bereich der Zeilentabelle beginnt, und an jedem Sprungziel; nicht im Prelude und nicht bei `calls`. Hat eine Funktion Code aus mehreren Dateien, hat sie einen Deskriptor je Datei und wechselt an diesen Stellen auch `TF.fn`.
* **`catch`**: der Block läuft über der Wurfstelle, macht aber mit `FIRE_TF_CATCH` den Frame seiner Funktion zum obersten; am Ende gilt wieder der der Wurfstelle.
* **Natives**: um den Aufruf eines Natives eines Packages und der Brücke `windows` steht `FIRE_TF_NAT("..."); ... FIRE_TF_NAT_END();`. Nicht bei einem Native, dessen Ergebnis ein C-Skalar ist, und nicht bei `graphics`: riefe so eines ein Lambda zurück, fehlte nativ sein Frame.
* **Debug** legt denselben Frame neben den des Debuggers (`DbgFrame`): dessen Namen sind andere, und die Kosten zählen dort nicht.
* **Module**: die Deskriptoren sind Daten des Moduls; die Einstellung steht im Schlüssel des Caches der statischen Bibliotheken. Ein Modul ohne Frames fehlt im Trace, der Rest stimmt. Bei `off` erzeugt der Generator nichts davon.

## 14. Die Wächter: Speicher, Stack, Absturz

Speichermangel und ein Stack-Überlauf sind Ausnahmen, die ein Programm fangen kann; ein Absturz (ein Fehler in einer Bibliothek in C) endet mit einer Meldung und einem Trace. Das gilt in der VM und im nativen Build gleich
(`fire_rt.h`, Abschnitt "The guards"; in der VM `vmGuardTrip` in `vm_core.c`):

* **`OutOfMemoryException`** ("Out of memory."): `fire_malloc`/`fire_calloc`/`fire_realloc` sind der Allokator der Laufzeit. Schlägt
  einer fehl, gibt `fire_mallocSlow` erst zurück, was der Pool der Objekte an leeren Blöcken hält (`objPoolTrim`), dann ein Viertel der **Reserve** nach dem
  anderen (1 MB, beim Start genommen), und versucht es jedes Mal noch einmal; (eine Anforderung, die größer ist als die ganze Reserve, rührt sie nicht an; haben andere Threads sie
  gerade verbraucht, wartet ein nativer Thread höchstens 0,2 s auf sie); gelingt es mit der Reserve, ist die Ausnahme
  **angemeldet** (`g_guard |= FIRE_GUARD_OOM`, `g_stackLimit = UINTPTR_MAX`, `g_tick = 0`) und wird am nächsten Eintritt einer fire-Funktion (die Prüfung
  des Stacks unten schlägt sofort an) oder am nächsten sicheren Punkt (`pollSignals`/`pollLoop`) geworfen - nicht mitten in der Laufzeit, die ihr NULL
  noch selbst behandelt. Wo der Fehlschlag eine Größe des Programms ist (`new int[n]`, `new byte[n]`, `new T[n][m]`, ein typisiertes Array), wirft die
  Laufzeit sofort (`allocArrOr`, `allocBufOr`, `fire_oomThrow`). Jede Größe über 281474976710655 (`FIRE_LEN_MAX`; mit 32-Bit-`int` und auf einem 32-Bit-System 2147483647) ist ebenfalls die `OutOfMemoryException`: ein Array oder Puffer ("An array of N elements is larger than one can be (at most 281474976710655).",
  `sizeTooLarge`; `ToUnicode(n)` eines Strings), ein String (`allocStrOr`/`strTooLong`: "A string of N characters is longer than one can be (at most
  281474976710655)." - die Verkettung `concat`, `Replace`, `PadLeft`/`PadRight`, `Join`; die Länge wird in 64 Bit gerechnet; ein String dieser Größe, für den
  der Speicher fehlt, ebenso, "Out of memory."), der Puffer eines `StringBuilder` über der Grenze. Wenn ein `catch` endet
  (`throwValueR` nach `h->fn`, `fire_guardCaught`), wird die Reserve wieder genommen. Ist noch zu wenig frei, nimmt sie kleinere
  Stücke und versucht es an den nächsten sicheren Punkten wieder. Reicht auch die Reserve nicht, ist es ein Absturz (unten).
* **Tabellen der Laufzeit** (die Slots, der Pool der Strings, die Liste der Zombies): sie verdoppeln sich. Fehlt dafür der Speicher, wachsen sie um ein Achtel, sonst um 256 zurückgehaltene
  Plätze, und die Ausnahme ist angemeldet; die Reserve bezahlt nie eine Verdoppelung. Das gilt auf dem PC; in der VM ebenso für ihre Slots (dort in Segmenten).
* **Schleifen ohne Aufruf**: ein Programm, das die Ausnahme fangen kann, prüft auch auf dem PC am Rücksprung einer Schleife, die Speicher anfordert, und am Ende eines `try`-Blocks (`fire_oomPoll`, wie die kleinen Ziele).
* **Was tödlich bleibt**: ein Thread, für dessen Stack der Speicher fehlt ("could not start a thread"), und die tiefe Kopie eines riesigen Objektbaums, deren Liste der Kopien nicht wachsen kann.
* **Die Größe der Reserve**: `--memory-reserve <Größe>|auto`, sonst `"memoryReserve"` des Projekts, sonst `"memoryReserve"` des Ziels (eingebaut oder
  aus `fire.native.json`), sonst auf dem PC 1 MB (`FIRE_OOM_RESERVE`); die VM hat immer 1 MB. Höchstens 1 GB, auf 16-Bit-Zielen 32000 Bytes. Auf dem PC
  kann weniger als etwa 256 KB zu wenig sein (der Pool der Objekte holt große Blöcke).
* **Kleine Ziele** (`FIRE_OOM_SMALL`; `dos32` und `esp32` 4096, `dos16` und `esp8266` 1024 Bytes; `freertos`, `bios16`, `win16` und wasm keine):
  hier gibt es weder die Prüfung am Eintritt noch den Handler für Abstürze. Der Generator schreibt den Mechanismus nur, wenn das Programm die Ausnahme
  fangen kann (ein `catch` ohne Typ, für `Exception` oder `OutOfMemoryException`; `fgTakesOom`) oder aus Modulen besteht - sonst ist der erzeugte
  Code derselbe wie ohne Reserve. Eine angemeldete Ausnahme wirft `fire_oomPoll`, hinter einem Test von `g_guard`, an diesen Stellen: am Rücksprung
  einer Schleife, die Speicher anfordern kann (`LoopAllocates`; mit Threads im vorhandenen `pollLoop`), bei `return` aus einem `try`-Block, am Ende
  eines `try`-Blocks, am Ende des Programms und eines `fire`-Threads. Am Ende des Programms ist sie eine Ausnahme, die niemand fängt (Exit-Code 1) - sie
  geht nie still verloren. Der Zustand gehört dem Strang, dessen Anforderung fehlschlug. Die Tabelle der Slots wächst dort, solange noch 32 Plätze frei
  sind, damit sie nicht aus der Reserve bezahlt werden muss. Ist die Reserve verbraucht, endet das Programm wie ohne sie: "fire runtime error: Out of
  memory.", Exit-Code 1.
* **`StackOverflowException`** ("Stack overflow: the calls are nested too deeply."): nativ prüft jede fire-Funktion (nicht die oberste Ebene) beim
  Eintritt `FIRE_STACK_LOW()` - `__builtin_frame_address(0) < g_stackLimit`, ein Vergleich mit einer Variablen des Strangs. Die Grenzen je Strang
  (`fire_stackGuardBounds`): weich ist ein Achtel des Stacks, mindestens 32 KB, höchstens 256 KB über dem Ende; hart ein Viertel davon (mindestens
  16 KB); unter 128 KB Stack keine Prüfung. Der Haupt-Thread nach `getrlimit(RLIMIT_STACK)` (unbegrenzt: 8 MB), ein Thread nach
  `pthread_getattr_np`/`pthread_attr_get_np`/`pthread_get_stackaddr_np`/`VirtualQuery`, ein Task nach seinem Coroutinen-Stack (`taskEntry`). Die VM
  zählt ihre Frames (`VM_FRAMES_SOFT` = `VM_FRAMES` - 512) und ihren Operandenstapel (`VM_SP_SOFT`) in `vmPushCall` und `vmRoom`, und prüft dazu den
  C-Stack (geschachtelte Läufe aus C). Beim ersten Überlauf gilt die harte Grenze (`FIRE_GUARD_SO`, die VM `FIRE_GUARD_FRAMES`), damit der `catch`, der
  auf der Wurfstelle läuft, noch Raum für seine Aufrufe hat; endet er, gilt wieder die weiche. Wird die harte Grenze erreicht, während eine
  `StackOverflowException` behandelt wird, ist es ein Absturz ("Stack overflow: the stack ran out while a StackOverflowException was being handled.").
  Der Trace der Ausnahme beginnt in beiden bei der Funktion, deren Aufruf überlief (die VM lässt den eben angelegten Frame aus: `traceSkip`).
* **Der Schalter des Stack-Wächters**: die Prüfung am Eintritt erzeugt der Generator nur, wenn der Wächter an ist
  (`FcLinked.noStackGuard`, cppgenerator3.c). `--stack-guard on|off|auto` (prozessweit, vor allem anderen), die Einstellung `"stackGuard"` des Projekts
  (`auto`, `on`, `off`), sonst `auto`. Die Regel von `auto` steht an **einer** Stelle, `fcStackGuardAuto` in linker.c: aus in `performance`, an in
  `debug` und `release`. Ohne den Wächter ist ein Stack-Überlauf ein Absturz: der Handler auf seinem eigenen Stack
  (`sigaltstack`; Windows: der VEH mit `EXCEPTION_STACK_OVERFLOW` und `SetThreadStackGuarantee`, die Schutzseite) schreibt "Fatal error: Stack overflow:
  the calls are nested too deeply (SIGSEGV on the stack)" ohne Adresse (sie wäre bei jedem Lauf eine andere) und den Trace, Exit-Code 70. Eine
  angemeldete `OutOfMemoryException` wartet dann auf den nächsten sicheren Punkt (mit Threads der Rücksprung einer Schleife); ohne einen fällt das
  Programm, wenn auch die Reserve nicht reicht, wie oben als Absturz. Eine Bibliothek der Linkage static/shared mit anderem Schalter ist eine eigene
  Variante (`stackguard off` im Schlüssel, staticlinkage.c). Die VM zählt ihre Frames unabhängig davon. Gemessen (gcc -O2, Release, `fib(38)`, das
  Beste von acht Läufen auf einer geteilten Maschine): mit dem Wächter 158 ms, ohne 141 ms (+12 %).
* **Kosten**: der Vergleich am Eintritt (der Stapelzeiger - `rsp`/`esp`/`sp` über `asm`, nicht `__builtin_frame_address`, das jede Funktion einen
  Frame-Zeiger anlegen ließe -, ein Laden aus dem TLS bzw. Strang-Zustand, ein Vergleich, ein nicht genommener Sprung); der Allokator: ein inline-Test auf
  NULL. Die Prüfung zählt für die Traces nicht als Wurf (`TraceCannotThrow`): eine Funktion ohne Frame bleibt ohne. Gemessen (gcc 13 -O2, Release,
  `fib(38)` - nur Aufrufe, der schlimmste Fall): 208 statt 183 ms (+14 %, das Beste von acht Läufen auf einer geteilten Maschine); die VM (`fib(30)`)
  ohne messbaren Unterschied. Ohne `FIRE_GUARDS` (C++, eine Bibliothek, Emscripten, grüne Threads, `FIRE_TLS_STRUCT`, ein unbekanntes System) sind die
  Makros leer bzw. die Aufrufe von `malloc` selbst, und ein Absturz endet mit dem Signal.

**Der Absturz** (`fire_crash`, die Signale). `fire_guardInit` (nativ aus `fire_init`, die VM am Anfang von `main`) installiert auf Linux, macOS und
den BSDs einen Handler für SIGSEGV, SIGBUS, SIGFPE und SIGILL (`SA_SIGINFO | SA_ONSTACK | SA_NODEFER`, ein eigener Stack von 64 KB über `sigaltstack`,
jeder Thread einen eigenen: `fire_guardThreadAltStack`), auf Windows einen Vectored Exception Handler (Zugriffsverletzung, Stack-Überlauf mit
`SetThreadStackGuarantee`, unzulässige Instruktion, Division durch null; alles andere - eine C++-Ausnahme, ein Breakpoint - geht weiter). Er schreibt
ohne Allokator und ohne stdio (`write(2)` / `WriteFile`) (SIGPIPE setzt `fire_guardInit` auf POSIX vorher auf `SIG_IGN`, auch wo die Handler
abgeschaltet sind: ein Leser der Ausgabe, der weg ist, ist der Fehler des Schreibens, nicht das Ende):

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
* den Trace der fire-Frames im Format von [2](#2-was-der-benutzer-sieht) - nativ die Kette `g_traceTop` (nur mit Trace, also nicht in `off`), die VM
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

`FIRE_NO_CRASH_HANDLER=1` lässt die Signale dem System (gdb, ein Core-Dump); unter AddressSanitizer und ThreadSanitizer installiert die Laufzeit keinen
Handler (sie haben ihre eigenen). Die VM beendet bei einem Absturz den ganzen Prozess, nicht nur das Skript (ein `fatal` beendet weiter nur das
Skript, L6).

**spark** (`Spark.Services.CrashReport`, `RunClient.Crash`/`Crashed`; `Runner.Crashed`): Exit-Code 70 nach einer Zeile `Fatal error: ...` auf stderr
ist ein Absturz - das Output-Panel und die Statuszeile sagen "The program crashed (exit code 70): <Grund> at <innerster Frame>", in der VM, nativ und
unter dem Debugger; die Zeilen des Traces stehen darüber im Output-Panel (ein Doppelklick springt wie bei jedem Trace). `terminate(70)` ohne die Zeile ist
kein Absturz.

**Was hart bleibt** (ein `fatal`: nativ Meldung und Exit-Code 1, die VM beendet das Skript): Invarianten der Laufzeit (ein unbekannter Opcode einer
Operation, ein Objekt, wo keins sein kann), feste Grenzen der Tabellen (Typargumente, Dimensionen, Pakete, Threads der VM), das Fortsetzen über ein
`finally` hinweg im nativen Build, `#timeout`, falsche Arten der Argumente eines `extern` (die Konvertierung kann nicht mittendrin abrollen), `sync` auf
einer Kopie, die nicht nimmt, das Laden einer Bibliothek der VM, die Fehler von `fire_tl`.

**Tests**: `native/4921` (die `StackOverflowException` dreimal, im `catch` weitere Aufrufe, als `Exception`), `native/4922` (mehr als 2^48-1
Elemente), `native/4923` (Linux: `setrlimit(RLIMIT_AS)` auf 1 GB, eine Liste läuft voll, zweimal), `native/4924` (Absturz: ein Überlauf während der
Behandlung), `native/4925` (Linux: SIGSEGV in `memset` der C-Bibliothek), `native/4926` (ein Überlauf in einem `fire`-Thread, nativ ein Task auf seiner
Coroutine), `native/4927` (Linux: SIGSEGV in einem `fire`-Thread, `<fire>` als äußerster Frame), `native/4928` (32-Bit-`int`: Strings über 2147483647 Zeichen),
`native/4932` (nur nativ, `//# build: --stack-guard off`: der Überlauf ist ein Absturz), `native/4933` (`-m performance --stack-guard on`: die
`StackOverflowException`), `native/6420` bis `6428` (die kleine Reserve: das Ziel `linux` ohne Wächter, `small-target.native.json`, und die Einstellung auf
dem PC), `linkage/memory-reserve` (Plan, Vorrang, Vorgaben der Ziele). Ein Fall, dessen `.unhandled` mit `Fatal error:` beginnt, erwartet den
Exit-Code 70 und vergleicht stderr ohne die Zeile `   ... N more frames ...` (`conformance.c` `cfIsCrash`); `//# needs: nosanitize` lässt einen Fall
unter `--sanitize` aus. spark: `RunTests.Crash` (services).

## 15. Der Absturzbericht eines Programms mit Fenster

Ein Programm mit Fenster (`#noconsole`, Subsystem gui unter Windows, z. B. spark.exe) hat keine Konsole: was auf stderr steht, liest
niemand. Endet es mit einer unbehandelten Ausnahme oder einem Absturz, zeigt es deshalb den Bericht selbst (fire_rt.h,
"The crash report of a program with a window"):

* **Wann**: am Ende des Programms durch eine unbehandelte Ausnahme (`reportUnhandledIn` ohne Präfix: das Hauptprogramm, die Ausnahme eines Threads, die
  dort ankommt; `fatalException` eines Programms ohne Ausnahmen), einen `fatal`/`unsupported` der Laufzeit ("fire runtime error: ...") und einen Absturz
  (`fire_crash`, die Signale, der VEH - der Text, den `fire_crashPut` schreibt, wird dafür in einem statischen Puffer mitgeschrieben, `fire_crashKeep`;
  die rohen Adressen von `backtrace_symbols_fd` als `   at 0x...`). stderr ist dasselbe wie bei einem Konsolenprogramm; danach eine Zeile, wohin der Bericht ging.
* **Wer**: der Generator schreibt in `fire_init` eines Programms mit `asmInfo->gui` nach `fire_guardInit()` den Aufruf
  `fire_crashWindowed("<#name>", "native, target linux, version 1.2.3.4")` (cppgenerator2.c; ohne `#name` heißt das Programm wie seine Datei). Unter
  Windows erkennt `fire_guardInit` es zusätzlich am PE-Kopf der eigenen .exe (`IMAGE_SUBSYSTEM_WINDOWS_GUI`) - so hat auch die VM, die mit einem
  Programm als gui-.exe gebündelt ist (cvm.c), den Bericht (nicht libfirevm). Ein Konsolenprogramm hat ihn nicht.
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
