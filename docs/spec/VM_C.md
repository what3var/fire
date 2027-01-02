# Die VM in C (`native/vm`)

`fire` ist die virtuelle Maschine von fire: ein Interpreter, der eine Programmdatei (`.fbc`, [BYTECODE.md](BYTECODE.md)) ausführt. Sie ist ein C-Programm aus einer
Übersetzungseinheit (`fire.c` bindet alles ein). forge übersetzt, `fire` führt aus: `forge run`, `forge test`, der Debugger von spark und jedes mit
`forge build --engine vm` gebaute Programm benutzen sie.

**Die Grundentscheidung**: die VM steht auf derselben Laufzeit wie ein natives Programm (`native/runtime/fire_rt.h`). Werte, Objekte, Besitzlisten, Ausnahmen, Texte, Einheiten,
JSON, Threads und der Debug-Agent sind dieselben; ein Programm verhält sich deshalb in beiden Engines gleich. Was nur die VM braucht, liegt in Tabellen daneben. In der
Laufzeit stehen ihre wenigen Eingriffe hinter `FIRE_VM`.

```
cc -O2 native/vm/fire.c -o fire -lm -lpthread -ldl          (Windows mit MinGW: -lws2_32 statt -ldl)
forge bytecode x.fire -o x.fbc && ./fire run x.fbc [args]   (fire neben forge findet dessen Bibliotheken; sonst FIRE_PKG_PATH=<ordner von forge>)
```

## Warum ein Interpreter auf der Laufzeit

Ein eigenes Wertmodell wäre die Alternative gewesen. Mit der Laufzeit sind Werte, Formatierung, Besitz, Ausnahmen, Threads und ihre Meldungen derselbe Code: VM und nativer Build können
sich dort nicht unterscheiden. Jeder Opcode ist die Funktion der Laufzeit, die der Generator für ihn aufruft; nur die schnellen Pfade (zwei Ints derselben Einheit) stehen im Interpreter
noch einmal.

**Der native Build darf dafür nichts bezahlen.** Was die VM mehr weiß, liegt in ihren Seitentabellen (Klasse je Id, Inline-Caches je Codeposition), nicht in neuen Feldern von `Value`, dem
Objektkopf, `FireClassDesc`, `Lam`, `OwnList` oder `Handler`; was die Laufzeit für sie braucht, steht hinter `FIRE_VM`. Wo das nicht reicht, verliert die VM und bekommt ihren eigenen Weg.

Daraus folgt:

* **Rückrufe ohne Kontext.** Der Generator erzeugt je Klasse, Typargument, Einheit und Methode eine eigene C-Funktion; die VM kann zur Laufzeit keine Funktionen erzeugen. Ihre Wege stehen
  unter [Rückrufe ohne Kontext](#rückrufe-ohne-kontext).
* **Die Konfiguration der Laufzeit steht beim Übersetzen fest.** Die VM nimmt die Obermenge (Ausnahmen, Threads, Reflection an). `#intwidth` und `#floatwidth` ändern Typen der Laufzeit:
  dafür gibt es [Varianten](#breiten).
* **Der Zustand der Laufzeit ist global** (Klassen, Einheiten, Handles, Handler). Programme laufen in einem Prozess nacheinander, nicht nebeneinander ([EMBED.md](EMBED.md)); nach jedem
  wird abgebaut bis auf null, und das nächste bekommt dieselben Ids.
* **Einheiten und Enums** eines Programms werden beim Start die Tabellen der Laufzeit, wie bei einem Plugin.
* **Ein Fehler der Laufzeit** (`fatal`) beendet das Skript, nicht den Prozess: `exitNow` ruft mit `FIRE_VM` zuerst `fire_vmExit`, das zum Starter des Skripts zurückspringt. Danach ist der
  Zustand halb fertig; der Starter setzt zurück, was er kennt. Was in einem abgebrochenen Zerstörungs-Batch lag, ist ein Leck - annehmbar für einen internen Fehler.
* **Das Modell von `catch`** ist das der Laufzeit: der Block läuft auf der Wurfstelle, abgebaut wird danach. Darum geht es nach einem `resume` dort einfach weiter, und ein Trace ist noch ganz da.

<a id="dateien"></a>

## Dateien

| Datei | Inhalt |
|---|---|
| `fire.c` | das Programm: Befehlszeile, Programme nacheinander in einem Prozess, Abbau nach jedem, die Varianten der Breiten, das Payload eines gepackten Programms |
| `vm.h` | die Datenstrukturen: `VmProgram`, `VmClass`, `VmProto`, `VmChunk` (das geladene Programm), `Vm`, `VmFrame`, `VmScope`, `VmHandlerRec` (die Ausführung) |
| `vm_load.c` | der Lader für `.fbc` |
| `vm_core.c` | Scopes, Klassen und ihr Layout, die Wahl einer Methode, Zugriffsrechte, Aufrufe, die Rückrufe der Laufzeit |
| `vm_run.c` | die Schleife über `opcodes.def` ([Der Sprung zum nächsten Befehl](#der-sprung-zum-nächsten-befehl)); Typprüfungen zur Laufzeit, `finally`, Abwicklung |
| `vm_fuse.c` | die [verbundenen Befehle](#verbundene-befehle) |
| `vm_block.c` | die [Blöcke ohne eigenen Scope](#blöcke-ohne-eigenen-scope) |
| `vm_threads.c` | Threads, Tasks, Aktoren, Sektionen, Abbruch |
| `vm_natives.c` | die Natives: Tabelle nach Namen, Bindung beim Laden |
| `vm_pkg.c` | die Bibliotheken der Packages über die C-ABI, der Host `fire_host`, `libfire_gfx` |
| `vm_frame.c` | der Rahmen eines Skripts (`--frame=<datei>`): Ordner, Hosts, Programme, Umgebung und Natives ([SANDBOX.md](SANDBOX.md#the-frame)) |
| `vm_lib.c` | `Library` und `extern`: Aufrufe nach einer Signatur, die erst zur Laufzeit feststeht |
| `vm_plugin.c` | fire-Plugins (`.fireplugin`) |
| `vm_reflect.c`, `vm_json.c` | Reflection und Probes; die Tabellen für die JSON-Engine |
| `vm_trace.c` | Stack-Traces ([STACKTRACE.md](STACKTRACE.md)) |
| `vm_group.c` | die Handler der Fenster als Mitglieder der Gruppe des Hauptprogramms ([Handler, die warten](#handler-die-warten)) |
| `vm_debug.c` | der Debugger |
| `vm_dangle.c` | Debug: die Warnung vor Verweisen, die ihr Objekt überleben |
| `vm_devhost.c` | die Geräte eines Wirtsprogramms über TCP |
| `vm_exec.c` | `fire exec` |
| `vm_embed.c` | libfirevm: die VM als Bibliothek ([EMBED.md](EMBED.md)) |

<a id="das-programm-fire-schritt-7"></a>

## Das Programm `fire`

```
fire run [--stats] [--time] [--debug <spec>] [--sandbox[=<spec>]] <programm.fbc> [--] [<argumente>]   ein Programm; was ihm folgt, ist Environment.Args
fire [--stats] [--time] [--debug <spec>] a.fbc [b.fbc ...] [-- <argumente>]                           Programme nacheinander in einem Prozess
fire exec [--pause-at-exit] [--report <basis>] [--name <text>] [--cwd <ordner>] [--env NAME=WERT]... [--] <programm> [<argumente>]
fire help | fire version
```

* **Exitcode**: 0; 1 nach einer Ausnahme, die niemand fängt; der Code von `terminate(code)`; 2, wenn ein Programm nicht geladen werden kann oder die Befehlszeile falsch
  ist; 70 nach einem Absturz. Bei mehreren Programmen der Code des letzten, das scheiterte.
* **`--debug <spec>`** ist `FIRE_DEBUG` ([Debugger](#debugger)), **`--stats`** zählt nach jedem Programm, was in der Laufzeit noch lebt, **`--time`** misst Laden, Lauf und Abbau.
* **`--sandbox`** lädt keine native Bibliothek (so führt forge die Generatoren von Packages aus); **`--sandbox=<spec>`** oder `FIRE_SANDBOX` setzt eine Regel nach
  Kategorien ([SANDBOX.md](SANDBOX.md)). Das Programm kann beides nicht abschalten.
* **`fire exec`** startet ein anderes Programm in dieser Konsole und endet mit dessen Exitcode (126/127, wenn es nicht startet). `--pause-at-exit` hält das Fenster danach offen.
  `--report <basis>` ist ein Seitenkanal für eine IDE: `<basis>.pid`, `<basis>.err` (eine Kopie von stderr), `<basis>.exit`. Wer `fire exec` beendet, beendet auch das Programm.

Umgebungsvariablen, die ein Wirtsprogramm setzt:

| Variable | Wirkung |
|---|---|
| `FIRE_PKG_PATH` | Ordner, in denen Bibliotheken von Packages gesucht werden (`:`, unter Windows `;`) |
| `FIRE_STDOUT_LINES=1` | stdout auch in eine Pipe zeilenweise schreiben (unter Windows ungepuffert) |
| `FIRE_PRINT_RECORDS=1` | ein `print` ist genau eine Zeile; ein Zeilenumbruch darin kommt als `\x1F` |
| `FIRE_DISPLAY_SHM=<datei>` | [Programme im Fenster der IDE](#programme-im-fenster-der-ide) |
| `FIRE_DEVICE_HOST=tcp:...;token=T` | [Geräte des Wirts](#geräte-des-wirts) |
| `FIRE_SIM_LINK=1` | mit `FIRE_DEVICE_HOST`: meldet, was das Programm mit den Pins des simulierten Chips tut ([Leitung zur Simulation](#leitung-zur-simulation)) |
| `FIRE_OWNER_PID`, `FIRE_END_WITH_PARENT` | mit einem anderen Prozess enden (`native/base/fire_lifeline.h`) |
| `FIRE_VM_CACHE` | der Ordner für ausgepackte Bibliotheken |

### Die Varianten der Breiten

<a id="breiten"></a>

`#intwidth 32|16` und `#floatwidth 32` sind in der Laufzeit eine Einstellung beim Übersetzen: `Value` und die gepackten Arrays hängen daran. Es gibt darum **eine VM je Paar von
Breiten**, aus denselben Quellen: `fire`, `fire-i32`, `fire-i16`, `fire-f32`, `fire-i32-f32`, `fire-i16-f32` (`forge build-vm <ordner> --all`). `fire` liest den Kopf der Datei und
startet bei anderen Breiten die Variante neben sich mit denselben Argumenten; fehlt sie, sagt es, welche es braucht. So bleibt der schnelle Weg ohne Abfragen.

Die Breite von `word` ist dagegen eine Einstellung zur Laufzeit (`FIRE_WORD_DYNAMIC`, aus `wordWidth` der Datei). Ein Wort liegt in 64 Bit mit Nullen darüber, ein Puffer
`word a[]` hat Elemente in der Breite des Programms. An die Bibliothek eines Packages geht ein schmaler Wortpuffer als Kopie in 64-Bit-Wörtern, die danach zurückgeschrieben wird.
forge schreibt für die VM immer 64; `tests/vm-word-width.sh` prüft 16 und 32.

<a id="gepackte-programme-schritt-8"></a>

## Gepackte Programme

`forge build --engine vm` (die Vorgabe von `build`) schreibt eine ausführbare Datei: `fire` mit dem Programm dahinter.

```
[fire] [Eintrag 0] [Eintrag 1] ... [Index] [Fuß]
Fuß (24 Bytes): uint64 Offset des Index, uint32 seine Länge, uint32 Version des Formats (1), "FIREVMP1"
Index: uint32 Anzahl; je Eintrag: uint8 Art (0 die Programmdatei, 1 eine Bibliothek), uint16 Länge des Namens, der Name (UTF-8, ein Dateiname),
       uint64 Offset, uint64 Länge, uint64 FNV-1a (64 Bit) der Bytes
```

Alles ist little-endian und nicht komprimiert. Beim Start liest `fire` den Fuß seiner eigenen Datei; ist ein Payload da, gehört jedes Argument dem Programm. Die Zeilentabellen
bleiben für die Stack-Traces in der Datei, außer bei `#stacktrace off`.

* **Bibliotheken der Packages** werden in den Cache des Benutzers ausgepackt, nicht aus dem Speicher geladen: Windows kann keine DLL aus dem Speicher laden. Der Ordner ist
  `FIRE_VM_CACHE`, sonst `$XDG_CACHE_HOME/fire/native`, `~/.cache/fire/native` oder `%LOCALAPPDATA%\fire\native`, darin einer je Satz von Bibliotheken. Eine Datei gilt nur mit richtiger
  Länge und Prüfsumme; geschrieben wird daneben und dann umbenannt. Das gemeinsame `/tmp` wird nicht benutzt - dort könnte jemand eine fremde Bibliothek ablegen.
* **Welches `fire`** gepackt wird, entscheidet forge ([FORGE_C.md](FORGE_C.md#builder-build)): das der Breiten des Programms.
* **Windows**: Subsystem (`#noconsole`), Symbol und Versionsinfo kommen in die Kopie von `fire.exe`, bevor das Payload dahinter steht.
  Signiert wird danach: signtool hängt die Signatur hinten an, `fire` sucht den Fuß dann davor (der Kopf sagt, wo sie beginnt).
* **Große Programme**: ab 1 MB liest `fire` die Programmdatei nicht in den Speicher. Es prüft sie stückweise und blendet sie dann aus der eigenen Datei ein (`mmap`, `MapViewOfFile`) - Ressourcen von
  100 MB kosten so keinen eigenen Speicher. forge schreibt sie auch stückweise dahin. Eine lose `.fbc` wird ganz gelesen: sie kann sich ändern, während sie läuft.

## Lader

Der Lader liest die Datei in der Reihenfolge, in der sie geschrieben ist, in die Arena des Programms. Drei Dinge macht er dabei zu denen der Laufzeit: die Einheitentabelle, die Enums
und die Klassen. **Namen sind interniert** - danach vergleicht die VM Namen als Zeiger. Nach dem Lesen bekommt jede Funktion ihre Klasse (`OwnerClass`), auch die der Lambdas und
Vorgabewerte darin. Ein Programm mit einer höheren Feature-Stufe oder einem anderen Format lehnt er mit einem Text ab, der die nötige Version nennt.

Übersprungen wird, was nur der native Build braucht (`keptMembers`, `receiverTypeArgs`).

## Interpreter

**Ein Strang, eine `Vm`.** Das Hauptprogramm und jeder fire-Thread haben eine eigene `Vm` mit Operandenstapel (65536 Werte), Frames (8192) und Scopes. Was dem Programm gehört -
Klassen, internierte Typargumente - liegt bei der des Hauptprogramms (`vm->top`).

**Scopes und Besitz.** Ein `VmScope` hat Slots und zwei Besitzlisten: `own` für das, was dem Scope gehört, `temp` für die Zwischenergebnisse der laufenden Anweisung. `own.parent` ist
der Scope außen. Ein Text oder Lambda, das aus einem Feld, einer globalen Variable oder einem Element gelesen wird, bekommt für die Dauer der Anweisung einen Zähler, damit Code
dazwischen es nicht freigibt. Nicht jeder Block bekommt einen `VmScope` ([Blöcke ohne eigenen Scope](#blöcke-ohne-eigenen-scope)). Ein Scope, von dem mit `&x` ein Zeiger existiert, gibt seine Slots erst am Ende des Programms frei.

**Aufrufe** laufen auf einem eigenen Stapel, nicht als Rekursion in C. Zwei Wege:

* aus dem Bytecode: `vmPushCall` legt einen Frame an, und die Schleife läuft weiter;
* aus der Laufzeit oder einem Native (ein Destruktor, `ToString`, ein Lambda, das C ruft): ein verschachtelter Lauf der Schleife (`vmCallNested`), bis der Frame zurückkehrt.

`vmPushCall` nimmt die Argumente vom Stapel in die Slots des neuen Scopes, wendet an, was `CopyArgs` über sie sagt (Kopie, `ref`, `take`, `try take`), wählt die Spezialisierung einer
generischen Methode und füllt Vorgabewerte. `retMode` sagt, was der Aufrufer bekommt: das Ergebnis, einen anderen Wert (ein Setter gibt den zugewiesenen) oder nichts.

Eine Methode mit Spezialisierungen oder mit `RawAdd` am Anfang (`[RawAdd]`, SPEC 8.5) hat ein Merkmal am `VmProto` (`aside`, vom Lader gesetzt); `vmPushCall` sieht bei allen anderen nur diese eine Null.
`vmRawAdd` versucht dann, den Wert selbst hinter das letzte Element zu legen, und der Aufruf ist ohne Frame zu Ende. Es lehnt ab, was nicht sicher dasselbe ergibt wie der Rumpf: benannte Argumente, Actors, ein
beobachtetes Objekt, ein Objekt der Globals in einem Thread, ein volles Array, ein Wert mit Besitzer oder einer, der umgewandelt werden müsste.

Für den üblichen Aufruf - alle Argumente da, keine Kopien, keine Vorgabewerte, keine Spezialisierung, kein Typparameter der Methode, kein Argument, das den Besitzer wechselt - gibt es einen kurzen Weg (`vmPushQuick`), ebenso für die übliche Rückkehr
(`vmReturnsQuick`: nichts gehört dem Scope, kein `finally`, kein Halter). Ob eine Methode dafür taugt, steht ab ihrem ersten Aufruf am `VmProto` (`quick`). Trifft eine Bedingung nicht zu, geht alles den vollen Weg;
beide ergeben dasselbe.

**Die Wahl der Methode** geht über den Namen: die Kandidaten der Klasse und ihrer Basisklassen, ohne überschriebene; die genaue Zahl der Parameter vor Vorgabewerten; bei
Überladungen nach Typ entscheiden die Werte. Hängt die Wahl nicht von den Werten ab, merkt ein Inline-Cache sie an der Stelle im Code ([unten](#was-sich-die-vm-merkt)). Die Hinweise des Compilers (`OverloadHint`) braucht
die VM nur, wo er eine bestimmte Überladung meint (eine Methodenreferenz) und wo er den Typ einer `ref`-Variable nennt (`ovRefType`, SPEC 5.4.3). Eine Property ohne Feld ist `get_`/`set_`. Methoden auf Basistypen stehen in den Erweiterungsklassen der Prelude
(`$string`, `$char`, ...), danach kommen die eingebauten.

**Zugriffsrechte** (`private`, `protected`) prüft die VM in Debug und Release, nicht in Performance.

**Typprüfungen**: `GuardLocal` und `GuardTop` prüfen einen Wert gegen einen erklärten Typ, der als Text im Programm steht (`DeclaredType`: Klassen, Interfaces, Alternativen, Einheiten,
Lambdas, Typparameter). Typparameter löst sie über die Typargumente des Objekts oder des Aufrufs auf.

**Ausnahmen** benutzen den Handler-Stapel der Laufzeit. Der Code eines `catch` läuft **auf der Wurfstelle**: die Frames darunter gibt es noch, deshalb kann `resume` dorthin
zurückkehren. Ein `catch`-Block ist ein Frame der Art `FR_CATCH`, der zur Funktion mit dem `try` gehört. Erst wenn er endet, wird abgewickelt; was dem `catch` selbst gehört, stirbt nach
den Scopes der Wurfstelle. `finally` hält auf dem Stapel, wie es betreten wurde (normal, Wurf, `return`, Sprung), und `EndFinally` macht dort weiter.
Verlässt eine andere Ausnahme den Block, liegt sein Handler in `vm->dead` und behält den Scope des `catch` (`deferred`), bis der Frame mit dem `try` landet oder seinen Scope verlässt: ein
`catch`-Frame darüber endet am selben Scope, aber die Wurfstelle darunter ist dann noch da. Ein `resume` räumt auf, was es überspringt (`vmResumeDead`); ein Handler, dessen `try` den fortgesetzten Wurf
umgibt, ist danach wieder angemeldet. Handler, die ein Wurf überspringt, weil ihr `catch` einen anderen Typ hat, liegen so lange in `vm->stepped` (`vmStepOver`): sie gehen mit ihrem Frame oder werden nach einem `resume` wieder angemeldet. `return` nimmt jedes `finally` seines Frames mit (`vmReturnFinally`), auch das hinter einem `try` ohne `finally`; `break` und `continue` aus einem `catch` melden
die Handler ab, die sie verlassen (`UnregisterHandler`).

**Das Ende eines Programms** beendet nur dieses Programm, nie den Prozess: auch nach einer unbehandelten Ausnahme, einem Fehler der Laufzeit (`fatal`) oder `terminate` läuft das
nächste. Danach ist nichts mehr da: Klassen, Einheiten, Enums und Texte werden abgemeldet. Wer der Laufzeit eine Tabelle hinzufügt, muss sie dort auch zurücksetzen.

### Der Sprung zum nächsten Befehl

GCC und Clang springen am Ende jedes Befehls über eine Tabelle von Labels direkt zum nächsten (`VM_LABELS`); alle anderen Compiler, und auch diese mit `-DFIRE_VM_SWITCH`, nehmen den `switch`. Der Code der Befehle ist
derselbe. Vor jedem Befehl steht eine einzige Abfrage, `g_vmLook.any`: ist ein Debugger da, oder ist ein anderer Thread in einer Sektion der Globals? Rechnen und Vergleichen zweier Zahlen ohne Einheit und
ohne besondere Breite erkennt die VM mit einem Vergleich der ersten acht Bytes beider Werte.

### Verbundene Befehle

Manche Befehle folgen sehr oft aufeinander: `i < n` und der Sprung dahinter, `this.x`, `a + b` zweier Variablen, das Ende einer Zählschleife. `vm_fuse.c` fasst solche Gruppen beim **ersten Aufruf** einer Funktion zu einem Befehl
zusammen. Das Dateiformat ändert sich nicht: die Nummern dieser Befehle beginnen hinter der letzten von `opcodes.def` und stehen in keiner Datei.

* Geändert wird nur das **erste Byte** der Gruppe. Alles dahinter bleibt: der verbundene Befehl liest dort seine Operanden, ein Sprung mitten in die Gruppe trifft die Befehle, die er kennt, und die Tabellen der Zeilen und der
  Ausnahmen und die Inline-Caches gelten weiter.
* Er nimmt nur den üblichen Fall (Zahlen ohne Einheit, keine Zwischenergebnisse mit Besitz, eine Klasse, die der Cache kennt) und fasst nichts an, bevor das feststeht. Sonst läuft die Gruppe, wie sie geschrieben ist, mit ihren
  Ausnahmen, Zeilen, Einheiten und Operatoren. Ein verbundener Befehl wirft darum nie, und kein sicherer Punkt liegt in einer Gruppe.
* Unter einem Debugger bleibt das Programm, wie es ist (`g_vmPlain`), und solange `g_vmLook.any` gilt, laufen die ursprünglichen Befehle (`vmPlainOp`).

Eine neue Gruppe ist eine Zeile in `VM_FUSES`, ihre Erkennung in `vmFuseAt` und ihr Code (`VM_FU`) in `vm_run.c`; `tests/cases/native/6610` bis `6617` prüfen die Ränder.

### Blöcke ohne eigenen Scope

Im Bytecode ist jeder Block ein Scope, weil er Objekte besitzen kann. Die meisten Runden einer Schleife besitzen nichts. `vm_block.c` sieht sich eine Funktion bei ihrem **ersten Aufruf** an und macht Blöcke, die es vertragen,
**flach**: sie haben keinen `VmScope`, ihre Variablen sind weitere Slots des Scopes außen herum. Das Dateiformat ändert sich nicht, und jeder Befehl behält seinen Platz und seine Länge.

* `EnterScope` wird zu `BlockIn`, `ExitScope` zu `BlockOut0` bis `4` oder `N` (die Zahl der Variablen, deren Slots er freigibt). Die Nummern stehen hinter denen der verbundenen Befehle und in keiner Datei. Tiefe und Slot in
  `LoadLocal` und seinen Verwandten werden einmal umgerechnet; oft sinkt die Tiefe dabei auf 0.
* **Wem etwas gehört, entscheidet weiter die Laufzeit.** Übernimmt ein flacher Block wirklich ein Objekt (`ClaimToScope`, `x.TakeLocal()`, `TakeUpwards()`), bekommt er in diesem Moment einen `VmBlock` mit eigener Besitzliste, und die flachen Blöcke
  um ihn herum ihren dazu. Die Listen hängen aneinander wie die der Scopes, für die sie stehen, und enden in derselben Reihenfolge. So kostet ein `any`, das nur manchmal ein Objekt hält, auch nur manchmal etwas, und
  `var x = list[i]` nichts: es gehört schon jemandem.
* Was von einer Anweisung davor noch in `temp` liegt, wartet in `VmBlock.aside`, bis der Block endet. Gezählte Texte gibt `BlockOut` frei, damit eine lange Schleife keine ansammelt.
* Langsame Wege fragen eine Tabelle, in welchem Block ein Befehl steht (`vmBlockAt`, 4 Bytes je Byte Code, nur für Funktionen mit flachen Blöcken).

**Einen echten Scope behalten**: ein Block direkt im globalen Scope (seine Slots sind die Globals), ein Block mit `try` und die Blöcke von `try`, `catch` und `finally` (die Abwicklung kehrt zu einem Scope zurück), der Block der Variable
eines `foreach` (Sammlung und Temporäre warten auf dem Stack), ein Block, von dessen Variable es eine Adresse gibt (`ref`), samt seinen direkten Kindern, ein Block, der in jeder Runde sicher etwas besitzt (`var p = new Point()`: dort ist der Scope billiger) -
und jeder Block um einen solchen. In einem flachen Block stehen also nur flache. Passt an einer Stelle nicht zusammen, wie sie von verschiedenen Sprüngen erreicht wird, bleibt die ganze Funktion, wie sie ist.

Unter einem Debugger (`g_vmPlain`) bleibt jeder Block ein Scope: er zeigt die Variablen je Block. `tests/cases/native/6640` bis `6651` prüfen die Ränder.

### Kleine Ziele

`-DFIRE_VM_SMALL` lässt die verbundenen Befehle und die flachen Blöcke weg und hält die Tabellen unten klein (4 statt 32, 16 statt 1024 Einträge): 9 KB weniger Code und 42 KB weniger RAM (gcc `-Os`, 64 Bit). Auf 32 Bit sind die Tabellen etwa halb so groß.
Builds für ESP32 und ESP8266 (`ESP_PLATFORM`, `ESP8266`) schalten es selbst ein.

### Was sich die VM merkt

Alles hier ist Wissen über eine Klasse, nicht über ein Objekt: ob es noch lebt, wird jedes Mal gefragt. Geschrieben wird es unter dem GIL, es gehört dem Programm (seine Arena) und ist
mit ihm weg - das nächste Programm im Prozess vergibt dieselben Nummern der Klassen neu und fängt leer an.

| Was | Wo | Wann es gilt |
|---|---|---|
| Methode, Feld | an der Stelle im Code (`vmIc`): eine Klasse, dazu die gefundene Methode oder der Index | dieselbe Klasse; wechselt sie, wird neu gesucht und geschrieben |
| Speichern in ein Feld | ebenso, der Index oder ab `VM_IC_INDEXES` die `VmFieldInfo` mit Index, Einheit und Typ | dieselbe Klasse; `vmFieldFits` fragt den Wert mit denselben Prüfungen wie `vmFieldStore`, nur ohne Suche nach Texten, und gibt ihn sonst dorthin. Ein Record steht nie darin: ob man schreiben darf, sagt das Objekt |
| Getter, Setter, `operator[]` und `[]=`, der Konstruktor bei `new` und `base()`, ein statisches Feld | an der Stelle im Code (`vmIc`), wie die Methode. Liest oder schreibt ein Getter, Setter oder `operator[]` nur ein Feld, steht dort ein `VmDirect`, und der Zugriff ist kein Aufruf mehr | dieselbe Klasse, und die Wahl hängt nicht von den Werten ab. Die Zugriffsrechte sind geprüft, bevor etwas hineinkommt |
| Index und Erklärung eines Feldes | eine Tabelle über Klasse und Name (`g_vmMembers`) für Stellen, die viele Klassen sehen | bis ein Programm oder ein Plugin kommt oder geht (`vmMembersForget`) |
| Das Typargument eines Objekts für einen Typparameter | `g_vmArgMemo`, die letzten 32 Fragen | dieselbe Klasse, dieselben Typargumente |
| „kein solcher Operator“ | an der Klasse, ein Bit je Operator (`VmClass.noOps`) | es gibt in ihr und ihren Basisklassen keinen Kandidaten mit einem Parameter. Eine Überladung, die nur diesen Wert nicht nimmt, zählt nicht |
| Eine Klasse passt zu einem erklärten Typ | am Typ, ein Bit je Klasse (`VmSpec.ok`); die Stelle im Code (`GuardTopType`, `GuardLocalType`) kennt nur ihren Typ | jede Klasse, die einmal passte. Eine Stelle, an der die Klasse wechselt, schreibt darum nichts um. Nicht für Typparameter und Typen mit Typargumenten: dort entscheidet das Objekt |

**Felder eines `frozen`-Objekts** mit erklärtem Typ merkt sich die Stelle ebenso, mit der Marke `VM_IC_FROZEN` am Zeiger: wer sie findet, fragt, ob das Objekt gerade entsteht
(der Konstruktor dieses Rahmens, sonst `frzInit`). Die Kette der entstehenden Objekte hängt am Rahmen (`VmFrame.frzNode`), ein `new` fordert dafür keinen Speicher mehr an.
Gezählt am 2.1.2027 (callgrind, Befehle je Objekt mit zwei `int`-Feldern): Klasse 2101, `frozen` 2393 statt 3054, `r with { ... }` 1946 statt 3499.

Bringt ein Plugin mit `class extends` Methoden für vorhandene Klassen, vergisst die VM alles davon (`vmPlForget`). Innerhalb eines Programms wird die Nummer einer Klasse nie wieder
vergeben, auch nicht nach `Unload`.

Rechnen und Vergleichen mit zwei `float` derselben Einheit steht in der Schleife selbst; `NaN` geht beim Vergleichen den Weg der Laufzeit, weil es dort einen Platz in der Ordnung hat.

### Die Wächter

Speicher, Stack und Absturz wie im nativen Build ([STACKTRACE.md](STACKTRACE.md#14-die-wächter-speicher-stack-absturz)). `fire.c` ruft am Anfang `fire_guardInit`. Dazu zählt die VM selbst:

* **Frames und Operandenstapel** prüft `vmPushCall` gegen eine weiche Grenze (512 Frames und 8192 Werte vor dem Ende), den C-Stack verschachtelter Läufe ebenso. Darüber wirft
  `vmGuardTrip` die `StackOverflowException`. Solange sie behandelt wird, gelten harte Grenzen, damit der `catch`-Block Platz hat; erreicht das Programm auch die, ist es ein Absturz.
* **Speicher**: die Laufzeit meldet eine `OutOfMemoryException` an, der nächste Aufruf wirft sie. `new T[n]` und Puffer werfen sofort.
* **Absturz**: der Handler schreibt die Frames der VM dieses Threads ohne Speicher anzufordern (`vm_trace.c`) und beendet den Prozess mit Exitcode 70.

`--stack-guard` und `--memory-reserve` gelten nur für native Programme; die VM zählt immer und hat immer 1 MB Reserve.

### Rückrufe ohne Kontext

Manche Rückrufe der Laufzeit bekommen keinen Zeiger auf einen Kontext, weil der Generator für jede Stelle eine eigene C-Funktion erzeugt. Die VM hat dafür diese Wege:

* **ein generischer Rückruf**, wenn der Wert selbst die Klasse nennt (Destruktor, `ToString`);
* **ein verstecktes letztes Capture** bei Lambdas: es trägt die Funktion, `Lam` bekommt kein Feld dafür;
* **zwei Zahlen vor den Argumenten** für das, was ein Thread oder eine Nachricht an einen Aktor braucht;
* **eine eigene Fassung** der Funktion der Laufzeit, die die Seitentabellen liest (Typargumente prüft sie mit `vmFitsDeclared`, Probes schreibt sie mit `vmProbedSet`);
* sonst **ein fester Vorrat an Trampolinen**, jedes mit seinem Index: 16 für Umrechnungsklassen von Einheiten, 256 für Arrays einer Klasse, 16 für `catch threads`. Sind es zu viele
  Einheiten, lehnt der Lader das Programm ab; zu viele `catch threads` sind ein Fehler der Laufzeit; ein Array bleibt ungetypt.

### Threads

Threads, Kanäle, Sektionen und Abbruch sind die der Laufzeit ([THREADING_DESIGN.md](THREADING_DESIGN.md)). Die VM läuft **mit der GIL** (`FIRE_GIL`): ein fire-Thread ist ein Thread des
Systems, aber fire-Code führt immer nur einer aus. Abgegeben wird sie am Eintritt einer Funktion, am Rücksprung einer Schleife, in jedem Warten der Laufzeit und während mancher
[Natives](#natives). Die globalen Variablen des Hauptprogramms liest ein Thread direkt; schreiben geht über eine Sektion.

Die GIL ist eine Ticket-Sperre, und eine Freigabe weckt nur den nächsten Wartenden. Mit einer gemeinsamen Bedingung für alle weckte jede Übergabe alle Threads, und Dutzende Threads
waren vor allem mit Aufwecken beschäftigt.

**`await [...]`**: jeder Aufruf außer dem letzten läuft auf einem eigenen Thread des Systems mit einem eigenen `Vm` (`fire_vmAwaitCall`), der letzte auf dem des Wartenden. Die Objekte
sind verliehen wie im nativen Build; erreichen zwei Aufrufe dasselbe lokale Objekt, laufen sie nacheinander.

<a id="handler-die-warten"></a>

**Handler, die warten** (`vm_group.c`): der Handler eines Fensters läuft auf dem Thread des Hauptprogramms, weil die Fenster ihm gehören, aber auf einem eigenen C-Stapel (`fire_coro.h`). Bis er zum
ersten Mal wartet, ist er ein gewöhnlicher Aufruf im selben `Vm`, Stack-Traces und Debugger sehen alles darunter. Wartet er, legt die VM seinen Teil der Rahmen und des Operandenstapels beiseite und
das Fenster macht weiter; er kommt bei einem späteren Warten des Hauptprogramms oder beim nächsten `Tick` wieder dran (`fire_host.group_run`). `Vm.low` sagt, wo der Teil dessen beginnt, der gerade
läuft. Wartet er mitten in einem Native, das er selbst aufgerufen hat, gibt er den Thread nicht ab, die anderen Handler laufen aber weiter.

TinyCC kennt keinen thread-lokalen Speicher. Eine damit gebaute VM hält, was je Thread gilt, in der Struktur der Laufzeit für einen Thread (`FIRE_TLS_STRUCT`; der Teil der VM ist `VmTls`). Neue
Variablen je Thread gehören deshalb dorthin und nach `vm.h`, nicht nur hinter `FIRE_TLS`. Ein Programm aus TinyCC gibt außerdem alle seine Symbole an geladene Bibliotheken weiter; die Bibliotheken
der Packages sind darum mit `-Bsymbolic` gebunden und bleiben bei ihrer eigenen Laufzeit.

## Natives

Ein Native hat im Bytecode eine Nummer: zuerst die festen aus `native/tables/natives.def`, dann die der eingebauten Importe (`bridges.def`: graphics, windows, reflection), dann die der Packages,
die die Datei mit ihren Bibliotheken nennt. Der Lader bindet jede nach Namen an eine Funktion der VM oder an eine Bibliothek, die beim ersten Aufruf geladen wird. `"host": true` im
Manifest eines Packages heißt: diese Funktion hat die VM selbst (`Sleep`, die Wartefunktionen der Geräte).

### Pakete

`vm_pkg.c` spricht mit den Bibliotheken der Packages über die C-ABI (`native/abi/fire_pkg_abi.h`).

* **Gesucht** wird in den Ordnern von `FIRE_PKG_PATH`, neben der Programmdatei und im Ordner von `fire`: im Ordner selbst, in `Packages/<paket>/lib/<rid>/` und in `Prebuilt/<paket>/<rid>/` - die aus `Prebuilt/` nicht, wenn forge sie im Store als unpassend markiert hat (`<bibliothek>.unfit`, [packages](../packages/README.md)).
  Heißt die Bibliothek auf diesem System anders als auf dem, das übersetzte (`libfire_pkg_x.so`, `fire_pkg_x.dll`), nimmt die VM den Namen dieses Systems.
* **Werte** gehen als Daten hinüber: Zahlen, Texte (ohne Kopie, beide sind UTF-16), Arrays kopiert, Byte- und Wortpuffer per Referenz. Ein Objekt oder ein Zeiger ist eine `ArgumentException`.
* **Ausnahmen** kommen als Name der Klasse und Text. Die VM baut sie mit dem Konstruktor eines Parameters, sonst mit dem der wenigsten (der Text zuerst, der Rest `undefined`). Der native
  Build tut dasselbe (`tests/package-native-errors.sh`).
* **Lambdas** bekommen einen Handle, der bis zum Ende des Programms lebt. Ein Aufruf auf dem Thread der VM läuft sofort; eine Ausnahme darin wirft die VM am Aufruf des Natives, wenn er
  zurück ist. Von einem fremden Thread wird der Aufruf gemerkt und am nächsten **sicheren Punkt** ausgeführt: am Rücksprung einer Schleife, in `Sleep` und den anderen Wartestellen, bei `sync globals`
  und am Ende des Programms - nach `#globaljobs`. Der Aufruf eines Natives ist kein sicherer Punkt: sonst liefen Handler mitten in einer Anweisung.
* **Dienste** (`request_service`) laufen an denselben Punkten, etwa der Zyklus der Fenster; **Leerlauf** (`fire_pkg_idle`) in jeder Runde eines Wartens; mit **`hold`** hält eine Bibliothek das Ende
  des Programms auf, solange zum Beispiel ein Fenster offen ist.
* **Ohne die GIL** läuft ein Native, der nichts Gemeinsames bekommt (keine Lambdas, keine Puffer globaler Variablen) und dessen Bibliothek keine Dienste hat. Ein Thread, der währenddessen eine
  Sektion braucht, nimmt sie sich selbst (`fire_vmGrantAway`); das Hauptprogramm wartet danach, bis sie fertig ist.
* **Warten in einem Native** des Hauptprogramms (`fire_host.wait`, etwa der Takt der Bilder eines Fensters) und jeder Rückruf geben die Sperre der Bibliothek frei und lassen die anderen Threads
  laufen.
* **Steht ein Native in einem Aufruf des Systems** (`fire_host.away`, in den Packages `fire_awayCall`/`fire_backCall`: ein Bild mit VSync, `Present` unter Windows), haben die anderen Threads so lange
  die GIL. Die Sperre der Bibliothek bleibt; nur auf dem Rückweg ist sie kurz frei, weil ein Thread mit der GIL auf sie warten kann. Ohne das kam ein Thread einmal je Bild an die Reihe und gab
  die GIL bei jedem Native wieder her: 3000 kleine Aufrufe neben einem Fenster mit Animation dauerten 48 Sekunden statt 0,2 (`linkage/native-stands-in-system`).
* **Zurück aus einem Native ohne die GIL** bittet ein Strang den Inhaber um die GIL (`gilAcquireBack`, `FIRE_ATTN_GIL`): der gibt sie nach 512 statt 4096 sicheren Punkten ab. Beide sehen bei der
  Übergabe kurz nach, ob sie schon an der Reihe sind, bevor sie im System warten. Gemessen am 2.1.2027 (4 Kerne): ein Thread mit 20 000 kleinen Natives neben einem rechnenden Hauptprogramm
  braucht 0,2 statt 2,0 Sekunden, das Hauptprogramm rechnet dabei gleich schnell; umgekehrt schafft das Hauptprogramm siebenmal so viele Natives neben einem rechnenden Thread, der dafür
  nicht länger braucht. Der Preis: neben einem Hauptprogramm, das ohne Pause Fenster zeichnet und dabei viele solche Natives ruft, bekommt ein rechnender Thread weniger Zeit (im Versuch
  175 statt 107 ms). Nach `Sleep` oder dem Warten auf einen Kanal gilt das nicht.
* graphics und windows teilen eine Bibliothek (`libfire_gfx`).

### `Library` und `extern`

`vm_lib.c` ruft C-Funktionen nach einer Signatur, die es zur Laufzeit liest: als Funktion mit 8 ganzzahligen und 8 Gleitkomma-Parametern. Das geht, wo beide Arten eigene Register der Reihe
nach haben: System V x86-64 und AArch64. Unter Windows x64 ist die Antwort "The signature of a native function is not known to this native build". `inline c` gibt es nur im nativen Build; ein Aufruf in der VM ist eine
`ArgumentException`.

## Plugins

`vm_plugin.c` lädt fire-Plugins ([NATIVE_BACKEND.md](NATIVE_BACKEND.md#plugins-phase-d-b), [PLUGINS.md](PLUGINS.md)). `Library.Load` einer `.fireplugin` - oder einer Bibliothek, neben der eine liegt - liest
Kopf und Programmdatei; das Verlinken macht ihre Klassen zu Klassen des laufenden Programms:

* **Prüfungen**: schon geladen (dann dieselben Klassen), Format und Feature-Stufe, die Breiten von `int`, `float` und `word` (die des Programms), die Schnittstellen der gemeinsamen Module, doppelte Klassen, fehlende Basisklassen.
* **Namen, Einheiten, Enums, Natives** des Plugins werden auf die des Programms umgeschrieben, neue angehängt. Tabellen wachsen als Kopie; die alten bleiben bis zum Ende des Programms, weil
  ein Thread sie gerade lesen kann.
* **Die statischen Felder** des Plugins und was in ihnen liegt gehören seinem eigenen Scope, nicht dem Thread, der es lädt. Lädt ein zweiter Thread dasselbe Plugin, wartet er auf die
  Initialisierer. `lib.Unload()` zerstört den Scope und setzt die Felder auf `undefined`; der Code bleibt bis zum Ende des Programms.
* **Der Debugger** bekommt die Quellen des Plugins als neue Quellen und wartet auf Haltepunkte darin.

Fälle: `tests/linkage/plugin*`, `vm-rf/0190`.

## JSON

Die Engine ist die des nativen Builds (`fire_json.h`). Die Tabellen, die dort der Generator schreibt - die Felder je Klasse, wie JSON sie sieht, mit Einheit, Element und Namen -, baut die VM beim
ersten Aufruf aus den Klassen des Programms.

## Reflection und Probes

Die Beschreibungen (`Type`, `Member`, Attribute) kommen aus den Metadaten der Programmdatei. Lesen, Schreiben, Aufrufen und Erzeugen nach Namen gehen durch dieselben Prüfungen wie der Code des Programms;
als Aufrufer gilt der erste Frame außerhalb der Bibliothek.

Ein Objekt mit Probes trägt eine Markierung. Ein `SetField` darauf geht durch `vmProbedSet`: die `changing`-Handler (einer mit `false` bricht ab), das Schreiben mit allen Regeln des Besitzes,
bei einem anderen Wert die `changed`-Handler, dann die Probes auf berechneten Properties, die das Feld lesen (`thisReads` in der Datei).

<a id="debugger-schritt-6-vm_debugc"></a>

## Debugger

Mit `FIRE_DEBUG` spricht `fire` das [Debug-Protokoll nativer Programme](NATIVE_DEBUG_PROTOCOL.md); ein Debugger sieht keinen Unterschied außer `"engine": "vm"` im `hello`. Das Protokoll selbst -
Transport, Befehle, Werte, Profiler, Threads - ist der Agent der Laufzeit (`fire_debug.h`). Die VM liefert, was ein nativer Debug-Build dafür erzeugt.

* **Halte**: ein Haken vor jeder Instruktion, nur wenn ein Debugger verbunden ist (sonst eine Abfrage). Er hält beim Betreten einer Zeile. Getter, Setter, Operatoren, Destruktoren, Vorgabewerte und
  Lambdas eines Natives sind für Schritte unsichtbar: Frames, die keine Aufruf-Instruktion gemacht hat.
* **Frames**: der Agent liest einen Schattenstapel (`DbgFrame`). Die VM baut ihn erst, wenn ein Thread anhält.
* **Unbehandelte Ausnahmen** halten vor dem Wurf an, wenn kein `catch` sie nähme. Was die Laufzeit selbst wirft, hält im Hauptprogramm auf der Wurfstelle.

**Grenzen**: über den Transport stdio erreicht die Eingabe nur, was `fire_dbgStdinRead` liest - die Natives der Packages lesen stdin selbst; spark nimmt darum TCP. Aufgaben von `await [...]` auf eigenen
Threads erscheinen als fire-Threads.

## Verweise, die ihr Objekt überleben (Debug)

Ein Objekt, das einem Aufruf gehört, stirbt mit ihm - auch wenn ein Feld oder ein Array einen Verweis darauf bekam. Die nächste Benutzung wirft eine `DestroyedException` weit weg von der Ursache. In Debug
merkt sich `vm_dangle.c` jedes Speichern eines solchen Objekts in ein Feld oder ein Element und meldet beim Tod des Objekts die Halter, die weiterleben, einmal je Stelle und Strang:

```
warning (line N): an Item is destroyed at the end of the call it belonged to, but the array in the field 'slots' of a Shelf still points to it (...)
```

<a id="spark-auf-der-c-vm-schritt-9"></a>

## Programme im Fenster der IDE

spark führt kein Programm in seinem eigenen Prozess aus. Eine Ansicht, die ein laufendes Programm zeigt (Vorschauen, der Schaltplan-Editor), startet `fire` als Kind; das Package `ui.host` ist die Seite des Wirts.

* **Bilder, Mauszeiger und Ereignisse** gehen über eine Datei, die beide abbilden (`FIRE_DISPLAY_SHM`, unter Linux in `/dev/shm`). Kopf mit 4 KB: `FIRESHM1`, ein Ring mit 1024 Ereignissen zu 128 Bytes, `frameSeq`,
  Breite, Höhe, Mauszeiger, pid; dahinter das Bild in RGBA. `frameSeq` ist ungerade, solange das Programm schreibt: der Wirt kopiert, wenn sie gerade ist und danach noch dieselbe - so braucht es keine
  Sperre zwischen den Prozessen. Das genaue Format steht in `packages/ui.host/native/fire_bridge_host.h`. Die Seite des Programms ist Teil von `libfire_gfx`, nicht des nativen Builds.
* **Nachrichten** an den Wirt sind `print` (mit `FIRE_PRINT_RECORDS`), **Befehle** an das Programm Zeilen auf stdin, die `extern string __HostCommand()` liest, ohne zu warten.

### Geräte des Wirts

Ein Programm, das spark startet, kann die Geräte benutzen, die spark gerade offen hat - sonst wäre der serielle Port belegt. `fire` verbindet sich über `FIRE_DEVICE_HOST` (TCP auf localhost, mit Token) und
füllt damit die Funktionen `dev_*` von `fire_host` (`vm_devhost.c`; der Server ist `tools/spark/services/59_devicehost.fire`). Ohne Variable oder Antwort nimmt das Package devices die Geräte der Maschine.

Binär, little-endian, eine Anfrage und ihre Antwort: Anfrage `u32 n, u8 op, i32 a, Nutzlast`, Antwort `u32 n, i32 Ergebnis, Nutzlast`; op 0 ist hello mit dem Token, 1 bis 16 sind die `dev_*` in ihrer Reihenfolge.
Empfangenes holt das Programm mit `poll`. Ein `dev_write` mit dem Handle -2 schreibt nicht, sondern meldet den Verkehr eines simulierten Geräts im Programm (für den Mitschnitt); auf die Antwort wartet die VM nicht.

### Leitung zur Simulation

Nur unter dem Debugger von spark (`FIRE_SIM_LINK=1`) öffnet die VM eine zweite Verbindung zum Geräte-Host (`native/abi/fire_sim_link.h`; hello mit `a = 2`). Die Datei gehört zum Agenten des Debuggers (`fire_debug.h`): ein nativer Debug-Build für den Desktop hat dieselbe Leitung, von `fire_dbgStart` bis `fire_dbgEnding`; dort fragen die Packages `fire_simHost` statt der Funktionen von `fire_host`. Ein Build ohne Debugger enthält nichts davon. Danach gehen Datensätze von 24 Bytes in beide Richtungen, ohne Antworten. Zu spark: jede Änderung einer Leitung von `gpio:sim` (Richtung, Pegel, Pull,
Open-Drain, PWM mit Frequenz und Anteil) mit der Zeit des Programms, dazu Beginn, Halt, Fortsetzen und Ende; das Format steht in `native/abi/fire_pkg_abi.h`. Das Package gpio gibt sie mit `fire_host.sim_send` ab, ein eigener Thread sendet, das Programm wartet nie. Die Zeit ist die
Laufzeit ohne die Pausen: sie steht, sobald ein Thread im Debugger steht. Schneller als etwa 25 000 Änderungen je Sekunde fallen welche weg, nie die letzte. Der Empfang ist `tools/spark/services/60_simulationlink.fire`.

Von spark kommen die Pegel, die die Schaltungen an die Leitungen legen (`FIRE_SIM_INPUT`: hoch, offen, stärker als der Ausgang, nicht mehr verbunden), und die Zahlen der Wandler am I2C-Bus (`FIRE_SIM_VALUE`). Ein zweiter Thread nimmt sie an; die Packages gpio und i2c holen
sie mit `fire_host.sim_take` ab, wenn das Programm einen Pin oder den Bus ansieht. Ist das Fach (256 je Gerät) voll, ersetzt der neueste Pegel einer Leitung ihren letzten. Eine Flanke bekommt den Zeitpunkt der Schaltung (`sim_now` ist die Zeit des Programms).

Über die Busse gehen drei weitere Datensätze. Zu spark: ein geschriebenes Register am I2C-Bus (`FIRE_SIM_REGISTER`) und die letzten vier Bytes an SPI (`FIRE_SIM_BYTES`). Von spark: welche Geräte die Schaltungen an den Bussen haben (`FIRE_SIM_THERE`), am Ende mit der Adresse 255: das waren alle. Bis dahin
wartet der erste Zugriff auf eine unbekannte Adresse oder die erste SPI-Übertragung, zusammen höchstens 3 s je Package. spark meldet das Ende erst, wenn das Dokument der Simulation offen ist.

Im Gleichschritt wartet das Programm auf die Schaltungen. spark schaltet ihn mit `FIRE_SIM_STEP` ein und aus; am Anfang ist er aus. Vor dem Lesen eines verbundenen Eingangs rufen die Packages `fire_host.sim_reach`: die Funktion schickt `FIRE_SIM_ASK` mit einer Nummer und
wartet auf `FIRE_SIM_REACHED` mit derselben, höchstens 250 ms. Ohne Gleichschritt kehrt sie nach dem Lesen einer Variablen zurück.

<a id="windows-m1-7"></a>

## Windows

`fire.exe` entsteht mit MinGW oder MSVC aus denselben Quellen. Eine `.fbc` ist auf allen Systemen dieselbe.

* **Argumente** kommen als UTF-8 aus der UTF-16-Befehlszeile, nicht aus `argv`; die Variante der Breiten startet mit derselben Befehlszeile (`CreateProcessW`).
* **Pfade** sind innen UTF-8 und werden mit den breiten Funktionen geöffnet; eine DLL mit vollem Pfad findet die DLLs neben sich.
* **stdout** ist im Textmodus (`\r\n`) wie bei einem nativen Programm.
* Ein gepacktes Programm für Windows packt forge unter Windows. Auf Linux geht es mit `FIRE_VM_EXE=fire.exe` für ein Programm ohne Bibliotheken von Packages.

<a id="stand-gegen-den-korpus"></a>

## Prüfen

* `forge conformance` führt die Fälle von `tests/cases` in der VM aus; `--engine native` vergleicht dieselben Fälle nativ. `tests/run-cases-vm.sh <forge>` tut dasselbe als Skript.
* `forge conformance native --wine` prüft `fire.exe` unter Wine, `tests/linkage` und `tests/wine` prüfen Plugins, Packen und Bibliotheken.
* **Performance** lässt nach SPEC Prüfungen weg; die VM behält die für Indizes und zerstörte Objekte. Ein natives Performance-Programm kann sich in solchen fehlerhaften Programmen anders verhalten.
* Mit `-fsanitize=address,undefined` und demselben Fall zweimal auf der Befehlszeile zeigt sich, ob ein Programm etwas zurücklässt.
* Geschwindigkeit: `tests/bench`, Ergebnisse in [BENCHMARKS.md](../BENCHMARKS.md).
