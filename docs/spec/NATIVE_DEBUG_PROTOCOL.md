# Debug-Protokoll nativer Programme

> **Stand 22.12.2026:** Die C#-Implementierung ist aus dem Repository entfernt (`src/`, `fire.sln`: die C#-VM mit M1, das C#-forge mit `fire.Native` und der
> C#-ember mit M3, zuletzt das C#-spark mit `fire.Testing` und `fire.Benchmarks`). forge ist C (`native/forge`), die VM ist C (`native/vm`), spark und ember sind
> fire (`tools/spark`, `tools/ember`). Die Seite des Debuggers ist heute in spark `tools/spark/services/55_debug.fire`; die hier genannten C#-Namen
> (`VM.StepLine`, `NativeDebugTransport.cs`, ...) sind die des entfernten C#-Codes.

Ein nativer Debug-Build (Modus `debug`, siehe [Natives Backend (AOT): fire -> C](NATIVE_BACKEND.md) "Debug-Builds") enthält einen Debug-Agenten (`fire_debug.h`, Teil der Runtime). Ist beim Start
die Umgebungsvariable `FIRE_DEBUG` gesetzt (auf einem ESP32: immer, über die Konsolen-UART, siehe "Transport"), verbindet sich das Programm mit dem Debugger (spark) und lässt sich von dort genauso steuern wie die VM
(`VM.StepLine`/`StepInto`/`StepOut`/`RunUntilBreakpoint`, `DebugScopeChain`, `DebugGlobals`, `DebugThisValue`, `PauseOnUnhandled`/`TryResumeUnhandled`). Dieses Dokument beschreibt
das Protokoll; die Semantik ist die der VM (unten, "Semantik").

Ohne `FIRE_DEBUG` läuft ein Debug-Build für den Desktop ohne Agent (die Haken im Code sind dann nur ein nicht genommener Sprung).

## Transport

Vier Wege, eine Schnittstelle im Agenten (öffnen, Nachricht senden, Bytes empfangen, schließen; `fire_debug.h`) und in spark (`INativeDebugTransport`,
`src/fire.Compiler/Debugging/NativeDebugTransport.cs`):

| Transport | gewählt durch | Leitung |
|---|---|---|
| **tcp** | `FIRE_DEBUG=tcp:127.0.0.1:PORT;token=T` (Desktop) | eine TCP-Verbindung, nur Nachrichten, eine pro Zeile |
| **stdio** | `FIRE_DEBUG=stdio[;token=T][;wait=MS]` (Desktop, für Tests), fest `FIRE_DEBUG_TRANSPORT_STDIO` (Ziel `freertos`, der Simulator `native/sim`) | stdout/stdin des Programms, gerahmt |
| **uart** | fest `FIRE_DEBUG_TRANSPORT_UART` (Ziele `esp32` und `esp8266`; der Generator setzt es im Debug-Build) | die Konsolen-UART (UART0 hinter dem USB-Seriell-Chip), gerahmt |
| **com** | fest `FIRE_DEBUG_TRANSPORT_COM` (Ziele `dos16`, `dos32`, `bios16`, `bios16-dos`; der Generator setzt es im Debug-Build) | ein COM-Port des PCs (8250/16550 direkt), gerahmt - `hello` nennt ihn `"transport": "uart"` |

* **tcp**: der Debugger lauscht auf `PORT` (nur localhost), das **Programm verbindet sich** als Client. `token` ist ein beliebiger Text ohne `;`, den das
  Programm in `hello` zurückschickt (der Debugger erkennt daran seinen Prozess). Kommt keine Verbindung zustande, schreibt das Programm
  `fire debug: cannot connect to ...` nach stderr und läuft ohne Debugger. Die Ausgabe des Programms (stdout/stderr) bleibt die Ausgabe des Prozesses.
* **Eine JSON-Nachricht pro Zeile** (UTF-8, keine Zeilenumbrüche in der Nachricht). Das Programm schreibt Zeichen außerhalb von ASCII als `\uXXXX`
  (UTF-16-Einheiten, auch einzelne Surrogate - ein fire-String ist UTF-16): jede Nachricht des Programms ist reines ASCII. Der Debugger darf über TCP UTF-8
  oder `\u` schicken, gerahmt schickt spark nur ASCII.
* `hello` nennt den Transport (`"transport": "tcp"`, `"stdio"`, `"uart"`; ein COM-Port eines PCs meldet sich als `"uart"` - für den Debugger ist es dieselbe gerahmte Leitung).
* Bis 12.2026 schrieb der Generator `FIRE_DEBUG_UART`/`FIRE_DEBUG_STDIO`, die Laufzeit prüft aber `FIRE_DEBUG_TRANSPORT_UART`/`_STDIO`: ein Debug-Build für ESP32,
  ESP8266 und FreeRTOS hatte deshalb keinen Transport. Behoben (der Generator schreibt die Namen der Laufzeit; Test `tests/linkage/esp8266-project`).

### Gerahmt (stdio, uart, com)

Über **eine** Leitung laufen die Ausgabe des Programms, das Boot-Log und die Meldungen von ESP-IDF **und** die Nachrichten. Eine Nachricht ist eine Zeile für sich:

```
\x1E FD: <json> * <crc> \n          (ohne Leerzeichen; z.B.  \x1EFD:{"event":"exited","code":0}*2a5a)
```

* `\x1E` (Record Separator) und `FD:` beginnen den Rahmen, `<crc>` ist die **CRC-16/CCITT-FALSE** (Polynom 0x1021, Start 0xFFFF, ohne Spiegelung und ohne
  Schluss-XOR; Prüfwert von `123456789`: `29b1`) der Bytes von `<json>`, vier Hex-Ziffern. Ein Rahmen, dessen Form oder CRC nicht stimmt (auf der Leitung
  verfälscht), wird **verworfen** - auf beiden Seiten. Ein Rahmen, dessen `\x1E` auf einer seriellen Leitung verloren ging (ein Byte, das beim Öffnen des Ports
  in den FIFO fiel), wird auch erkannt: `FD:` am Anfang einer Zeile mit richtiger CRC; stimmt die CRC nicht, ist es Eingabe des Programms (eine Eingabezeile, die mit `FD:` beginnt und
  zufällig eine richtige CRC hat, kann ein Programm nicht lesen). `\r` vor dem `\n` wird ignoriert (ESP-IDF schreibt `\r\n`).
* Alles andere ist **Konsole**: spark trennt (Demultiplexer) - Rahmen zum Debugger, der Rest zeilenweise ins Output-Panel; ein Rahmen mitten in einer Zeile der
  Konsole wird aus ihr herausgeschnitten. Das Programm schreibt einen Rahmen **am Stück** unter der Sperre von stdout (`flockfile`): erst wird ausgegeben, was das
  Programm vorher schrieb (`fflush`), dann der Rahmen mit einem `write` - ein `print` eines anderen Threads zerteilt ihn nie.
* **Richtung Programm**: Befehle als Rahmen; jede andere Zeile ist **Standardeingabe des Programms**. Der Agent liest die Leitung (auf dem ESP32 gehört ihm die
  Empfangsseite der UART: `uart_driver_install`, die Konsole schreibt dann über den Treiber), ein Rahmen beginnt mit `\x1E` am Anfang einer Zeile, alle anderen
  Bytes gehen sofort in einen Puffer, aus dem `IO.Stdio.ReadLine`/`ReadAll`/`Read` des Programms lesen (`fire_dbgStdinRead`, wartet ohne GIL, bis etwas da ist;
  das Ende der Leitung ist das Ende der Eingabe). spark schickt die Zeilen des Eingabefelds unter dem Output-Panel so.
* **Warten auf den Debugger**: nach `hello` (und dem `stopped` mit Grund `entry`) wartet der Hauptthread **höchstens 3 s** (`FIRE_DEBUG_WAIT_MS`, auf dem Desktop
  `;wait=MS`; 0: ohne Grenze; auf einem Board nur zur Übersetzungszeit: `forge build -D FIRE_DEBUG_WAIT_MS=10000`, in spark das Feld **Warten** der Toolbar, Einstellung `spark.remoteWaits`) auf den **ersten Befehl** des Debuggers. Kommt keiner, schreibt das Programm `fire debug: no debugger within 3000 ms - running without
  one` nach stderr und läuft ohne Debugger (Haken aus; später kommende Rahmen werden übergangen, die Eingabe geht weiter durch den Agenten). Kommt einer, bleibt es
  wie über TCP stehen, bis der Debugger es laufen lässt. spark schickt deshalb gleich nach dem `hello` einen Befehl (`threads`).
* Ein Board kennt kein Token und keine Umgebung: spark erkennt sein Programm an den **Hashes der Quellen** im `hello` (passen sie nicht: "das Board führt ein
  anderes Programm aus"). Ein zweites `hello` heißt: das Board ist neu gestartet (Reset, Absturz) - die Sitzung ist zu Ende.
* `terminate` startet ein ESP32 neu (`esp_restart`; ein Board hat keinen Prozess, der endet) - das Programm wartet dann wieder 3 s und läuft ohne Debugger.
* **`hello` als Befehl (späte Verbindung)**: ein Programm, das schon läuft, bevor die Leitung offen ist (ein DOS-Programm, das von Hand gestartet wird; ein Board, das nicht
  neu gestartet wurde), hat sein `hello` ins Leere geschrieben. Der Befehl `hello` (ohne Felder) lässt den Agenten es noch einmal sagen: `ok`, dann `hello` mit
  `"again": true` und - steht der Hauptthread noch an seinem Eingang - noch einmal das `stopped` mit Grund `entry`. spark (`DebugClient.AskHello`) schickt ihn jede Sekunde,
  solange es verbunden werden will; ein `hello` mit `again` und ein zweites `stopped entry` nach der Verbindung gelten nicht als Neustart. Ein `hello` **ohne** `again` bleibt
  der Neustart des Boards.
* Später: TCP über WLAN, andere Chips (USB-Serial-JTAG der C3/S3) als eigene Ziele.

### COM-Port eines PCs (`dos16`, `dos32`, `bios16`, `bios16-dos`)

Auf einem PC ohne Threads und ohne Betriebssystem, das einen Agenten-Thread bietet, läuft der Agent **ohne Thread** (`DBG_POLLED`): was auf der Leitung ankommt, liest
ein Interrupt in einen Ringpuffer (`native/platform/std/fire_dbg_com.h`: 8250/16550 direkt, FIFO an, IRQ 4 für COM1/COM3, IRQ 3 für COM2/COM4); der Agent holt es an den
**Zeilen-Haken** des Programms ab (`fire_dbgLineAt`), und solange der Hauptthread an einem Haltepunkt, Schritt oder am Eingang steht, wartet er in einer Schleife, die
die Leitung abfragt. Folgen:

* **Ein Thread, alles hält an**: ein Programm mit fire-Threads ist unter dem COM-Transport nicht geprüft (alle Threads laufen in einem Programm ohne GIL).
* **`pause` und Befehle während des Laufs** wirken erst an der nächsten Zeile des Programms - ein Programm in `Sleep` (DOS wartet in `delay`) oder in einer langen
  Rechnung ohne Zeilenwechsel antwortet erst danach (die Zeilen-Haken sind die einzige Stelle, an der der Agent die Leitung liest).
* **Ausgabe des Programms**: auf `dos16`/`dos32` geht sie, sobald der Agent verbunden ist, über die Leitung (als Zeilen zwischen den Rahmen) **und zusätzlich auf den
  Bildschirm** (`fire_dbgConsole`: dieselben Bytes, danach `fwrite`/`fflush` auf `stdout`/`stderr` des Programms - wer am PC sitzt, sieht, was das Programm sagt, auch ohne
  den Debugger). Auf die Leitung kommt nichts doppelt: die Rahmen schreibt allein der Agent (in einem Stück), der Bildschirm ist der Strom der C-Bibliothek, nicht die
  Leitung; `fire debug: waiting ...` und `no debugger within ...` gehen nach `stderr` (Bildschirm) und nicht über die Leitung. `bios16` schreibt seine Konsole ohnehin auf
  COM1 und den Bildschirm. Die **Eingabe** (`IO.Stdio.ReadLine`) kommt von der Leitung (nicht vom Tastenfeld; sie wird nicht auf dem Bildschirm wiederholt).
* **Port und Baudrate**: Standard COM1, 115200, 8N1 (`bios16`: immer COM1, 0x3F8). Zur Übersetzungszeit `-D FIRE_DEBUG_COM=2 -D FIRE_DEBUG_BAUD=9600`, zur Laufzeit in der
  DOS-Umgebung `FIRE_DEBUG=COM2[:9600][;wait=MS]`. Der Port gehört dem Agenten: das Programm darf ihn nicht selbst öffnen (`devices`).
* **Warten**: nach dem Start schreibt das Programm `fire debug: waiting for the debugger on COMn (B baud), 30 s` nach stderr und wartet höchstens **30 s** (`;wait=MS`;
  0: ohne Grenze) auf den ersten Befehl - mehr als die 3 s eines Boards, weil ein PC-Programm von Hand gestartet und der Debugger danach verbunden wird. Das Fenster
  ist **einstellbar**: zur Übersetzungszeit `-D FIRE_DEBUG_WAIT_MS=60000` (ersetzt die 30 s bzw. bei Boards die 3 s; `forge build -D NAME=WERT` reicht das als Makro des
  erzeugten C weiter), zur Laufzeit `;wait=MS` der DOS-Umgebung (die Umgebung gewinnt). spark setzt das Build-Define aus dem Feld **Warten** der Toolbar (siehe unten);
  eine Umgebungsvariable eines PC-Programms kann spark nicht setzen. Der Debugger fragt
  mit `hello` (siehe oben) nach dem Gruß, bis er ihn hat.
* `terminate` beendet das Programm (`exit`), bei `bios16` hält die Maschine an (`isa-debug-exit` in QEMU).
* **Geprüft** mit den echten Werkzeugen (Open Watcom, DOSBox-X mit `serial1=nullmodem` an einen TCP-Port, QEMU mit `-serial tcp:`) und dem Client `tests/retro/tools/dbgclient.py`:
  die Fälle `retro/dos16-debug`, `retro/dos32-debug`, `retro/bios16-debug` (hello, Haltepunkt in einer Funktion, Variablen, `evaluate`, Schritt, Eingabezeile, Ausgabe, `exited`);
  bei `dos16`/`dos32` läuft das Programm unter DOSBox-X mit `> SCREEN.TXT` und `--screen` prüft, dass die Ausgabe auch auf dem Bildschirm ankam (`screen: ...`) und kein Rahmen
  (`\x1E`) dort gelandet ist (`screen frames 0`). Die Fälle brauchen Open Watcom, DOSBox-X und QEMU (`tools/setup-retro.sh`) und liefen in der Umgebung, in der diese Änderung gemacht wurde,
  nicht - dort sind nur forge (`-D NAME=WERT`) und spark (Tests der Toolbar und der Dienste) geprüft.
  **Nicht geprüft**: eine echte serielle Leitung, ein echter PC, Windows 3.x (`win16`: kein Transport, siehe [Old PCs](../targets/dos.md)).

## Nachrichten

Befehle (Debugger -> Programm) haben eine Nummer und einen Namen, die Antwort nennt die Nummer:

```json
{"id": 7, "cmd": "scopes", "thread": 1}
{"re": 7, "ok": true, "scopes": [...]}
{"re": 8, "ok": false, "error": "thread 3 is not paused"}
```

Ereignisse (Programm -> Debugger) haben `event` und keine Nummer. Antworten und Ereignisse kommen in der Reihenfolge, in der sie entstehen; die Antwort auf
`continue`/`step` kommt vor dem `stopped`, das der Lauf später auslöst. Unbekannte Felder werden ignoriert (beide Seiten), unbekannte Befehle beantwortet das
Programm mit `ok: false`.

### Ereignisse

**`hello`** - das erste, was das Programm schickt:

```json
{"event": "hello", "protocol": 1, "token": "T", "engine": "native", "pid": 4711, "target": "linux", "mode": "debug", "transport": "tcp",
 "firstUserSource": 3, "mainThread": 1,
 "sources": [{"index": 0, "file": null, "hash": null}, {"index": 3, "file": "/home/me/p/main.fire", "hash": "9f86d08..."}]}
```

`sources`: alle Quellen des Programms in der Reihenfolge der Quellindizes (der Index von `Chunk.MarkLine`, einer Position, eines Haltepunkts): `file` wie
`LinkedProgram.SourceFiles` (null für den Prelude, die Preludes der Imports und eine Quelle ohne Datei), `hash` = SHA-256 (hex, klein) der UTF-8-Bytes des
Quelltexts, wie ihn der Compiler bekommen hat (`Convert.ToHexString(SHA256.HashData(Encoding.UTF8.GetBytes(text))).ToLowerInvariant()`), null für den Prelude
und die Libraries. Der Debugger vergleicht damit, ob seine Dateien zum Programm passen.

Direkt danach hält der Hauptthread an (`stopped`, Grund `entry`) und wartet auf den Debugger (wie der Hauptthread der VM in spark, der erst mit dem ersten
Befehl losläuft). Nichts vom Programm ist gelaufen, auch der Prelude nicht. Gerahmt wartet er nur 3 s auf den ersten Befehl (siehe "Transport"). `pid` ist auf
einem Board 0, `token` dort leer.

**`stopped`** - ein Thread hat angehalten:

```json
{"event": "stopped", "thread": 1, "reason": "breakpoint", "source": 3, "line": 12, "depth": 1}
{"event": "stopped", "thread": 2, "reason": "unhandled", "source": 3, "line": 7, "depth": 0,
 "exception": {"class": "ArgumentException", "message": "bad value"}}
```

`reason`: `entry` (Start), `breakpoint` (mit `conditionError`, wenn sich die Bedingung des Haltepunkts nicht auswerten ließ - der Thread hält dann an, siehe
"Bedingte Haltepunkte"), `step` (Ende eines `step`), `pause` (auf `pause` hin), `unhandled` (eine Ausnahme, die nichts fängt; angehalten an der
Stelle des `throw`, bevor etwas abgerollt wird), `thrown` (nur nach `exceptions` mit `thrown`: ein `throw`, den ein `catch` des Threads nimmt - auch er mit
`exception`; weiter geht es mit `continue`/`step`, die Ausnahme geht dann zu ihrem `catch`, `resume` gilt nicht). `depth` wie `VM.DebugCallDepth` (0 = oberste Ebene des Programms oder des Threads). `message` ist der Text der
Nachricht (`e.Message`: das geschützte Feld `message` hinter der Property, kein `ToString()`), fehlt, wenn die Klasse keine hat.

**`log`** - ein Thread hat einen Ablaufverfolgungspunkt passiert (ein Haltepunkt mit `log`, siehe "Bedingte Haltepunkte"); er hält nicht an:

```json
{"event": "log", "thread": 1, "source": 3, "line": 18, "text": "i=2 total=1"}
```

`text` ist die Meldung, jedes `{ausdruck}` durch den Text seines Werts ersetzt (ein String ohne Anführungszeichen, ein Objekt sein Klassenname, `Array[n]`;
ein Ausdruck, der scheitert: `<error: grund>`); `{{` und `}}` stehen für `{` und `}`. Additiv seit 1.12.2026.

**`thread`** - ein fire-Thread ist entstanden: `{"event": "thread", "thread": 2, "name": "Fire #1"}`. Er läuft sofort im Modus `continue` mit den aktuellen
Haltepunkten (wie `DebugThreadContext.ForFireThread`).

**`threadExited`** - ein fire-Thread ist zu Ende: `{"event": "threadExited", "thread": 2}`.

**`exited`** - das Programm endet: `{"event": "exited", "code": 0}` (danach schließt es die Verbindung). Auch nach `terminate`, nach einer unbehandelten Ausnahme
(`code` 1) und nach `leave`/`terminate(n)` des Programms.

**`profile`** - nur nach dem Befehl `profile`: kommt direkt vor `exited` und nennt jede Zeile mit Code als `[source, line, hits, us]`:

```json
{"event": "profile", "lines": [[3, 1, 1, 4], [3, 2, 101, 35], [3, 3, 100, 120], [3, 9, 0, 0]]}
```

`hits`: wie oft ein Thread die Zeile betreten hat. Gezählt wird beim Anfang ihres Codes; ein Sprung in ihre Mitte zählt nicht (`FIRE_DBG_J`: das Ende eines
Blocks, dessen Code noch zur letzten Zeile gehört), die Rückkehr aus einem Aufruf auch nicht. `us`: die Zeit in der Zeile bis zur nächsten, in Mikrosekunden.
Die Zeit eines angehaltenen Threads zählt nicht. Die Zeilen mit Code kennt das Programm aus seiner Tabelle (`DbgProgram.lines`): eine Zeile, die nie lief,
kommt mit `0, 0`.

**`sources`** - das Programm hat ein fire-Plugin geladen, das als Debug-Build Quellen mitbringt (`Library.Load`, [Natives Backend (AOT): fire -> C](NATIVE_BACKEND.md) "Plugins"):

```json
{"event": "sources", "plugin": "Kit", "sources": [{"index": 4, "file": "/home/me/p/Kit/kit.fire", "hash": "1c2f..."}]}
```

Die Quellen des Plugins bekommen die **nächsten Indizes** nach denen des Programms (und der Plugins davor); `file` und `hash` wie in `hello`. Ab jetzt melden
`stopped`, `trace` und Haltepunkte die Zeilen des Plugins mit diesen Indizes. Der Thread, der das Plugin lädt, sendet das Ereignis beim Registrieren (vor den
statischen Initialisierern des Plugins) und **wartet**, bis der Debugger den nächsten Befehl `breakpoints` geschickt hat (auch eine unveränderte oder leere Liste),
höchstens 2 s (`FIRE_DEBUG_PLUGIN_WAIT_MS`) - so gelten Haltepunkte in den Dateien des Plugins schon für seinen ersten Aufruf. Der Debugger antwortet deshalb sofort
mit `breakpoints` (spark: `NativeDebugTarget` nimmt die Haltepunkte nach Datei, `IDebugTarget.SetFileBreakpoints`, die in den neuen Dateien liegen, dazu) und schickt
davor keinen Befehl, der Werte liest (er bräuchte die GIL, die der wartende Thread hält). Ein Plugin, das kein Debug-Build ist, sendet nichts (seine Zeilen melden
die Quelle 0). Die Felder eines Objekts einer Klasse des Plugins (`expand`) nennt das Plugin selbst (seine Tabelle `DbgClass`); `set` auf ein Feld eines solchen
Objekts setzt es direkt (ohne den Setter der Klasse).

### Befehle

`thread` ist die Nummer eines Threads (`hello.mainThread`, `thread`-Ereignisse). Befehle, die Werte lesen (`trace`, `scopes`, `this`, `expand`, `set`), brauchen
einen **angehaltenen** Thread; `globals` und `expand` auf `g:`-Pfaden gehen in einem Programm mit Threads immer (der Agent liest unter der GIL), in einem
Programm ohne Threads nur, solange der Hauptthread steht (sonst `ok: false`).

| Befehl | Felder | Antwort |
|---|---|---|
| `breakpoints` | `breakpoints`: `[[source, line], ...]`; ein Eintrag auch `[source, line, {"condition", "hitCount", "hitOp", "log", "near"}]` (additiv seit 1.12.2026, `near` seit 24.12.2026, siehe "Bedingte Haltepunkte") | ersetzt die Haltepunkte (für alle Threads, auch laufende) |
| `continue` | `thread` (fehlt: alle angehaltenen), `breakpoints` (bool, Standard true; false = bis zum Ende, wie `RunUntilEnd`) | sofort `ok`; später `stopped` |
| `step` | `thread`, `kind`: `line` (Step Over), `into`, `out` | sofort `ok`; später `stopped` (Grund `step`) - `out` auf Tiefe 0 ist `ok: false` (der Thread bleibt stehen) |
| `pause` | `thread` (fehlt: alle laufenden) | `ok`; ein laufender Thread hält an seiner nächsten Zeile an (`stopped`, Grund `pause`) |
| `threads` | - | `threads`: `[{"id", "name", "state": "paused"/"running", "reason", "source", "line", "depth"}]` (`reason`/`source`/`line` nur angehalten) |
| `trace` | `thread` | `frames`: `[{"function", "source", "line"}]`, innerster zuerst, `depth` + 1 Einträge (wie `VM.CurrentTrace`; ein Aufrufer steht auf der Zeile des Aufrufs) |
| `scopes` | `thread`, `frame` (Standard 0: der innerste; 1 sein Aufrufer, ... wie in `trace` - additiv seit 1.12.2026) | `scopes`: `[{"depth", "functionTop", "variables": [V...]}]` wie `VM.DebugScopeChain()` (innerster Block zuerst, bis zur Ebene der Funktion; auf der obersten Ebene leer); die Variablen eines äußeren Rahmens haben die Pfade `F:THREAD:FRAME:SCOPE:INDEX` (aufklappen und setzen wie die des innersten) |
| `globals` | `thread` (optional) | `variables`: `[V...]` wie `VM.DebugGlobals()` (die bisher angelegten globalen Variablen); mit dem `thread` eines fire-Threads zuerst dessen eigene Variablen der obersten Ebene (in der VM: der globale Scope des Threads) |
| `this` | `thread`, `frame` (wie bei `scopes`, additiv) | `value`: V oder null (wie `VM.DebugThisValue`: kein `this` gebunden); in einem äußeren Rahmen mit dem Pfad `h:THREAD:FRAME` |
| `expand` | `ref` | `children`: `[V...]` - Felder eines Objekts (in der Reihenfolge der Klasse, Basis zuerst) oder Elemente eines Arrays (`[0]`, `[1]`, ...) |
| `set` | `thread`, `ref`, `value` (Literal als Text) | `value`: V (der neue Wert) - siehe "Werte setzen" |
| `evaluate` | `thread`, `expression` (Text), `frame` (Standard 0: der innerste; 1 sein Aufrufer, ... wie in `trace`) | `value`: V, `name` ist der Ausdruck - siehe "Ausdrücke". Additiv seit 1.12.2026; ein älteres Programm antwortet `ok: false` (unbekannter Befehl). Ein Fehler des Ausdrucks ist `ok: false` mit seinem Grund, das Programm steht weiter |
| `resume` | `thread` | nur angehalten mit Grund `unhandled`: die Ausnahme wird ignoriert, der `throw` ergibt `undefined` (wie `TryResumeUnhandled`); der Thread bleibt angehalten, direkt hinter dem `throw` - danach `continue`/`step` |
| `terminate` | `code` (Standard 1) | das Programm endet sofort (`exited`) |
| `exceptions` | `thrown` (bool, Standard false) | `ok`; mit `thrown` hält jeder Thread auch an einem `throw` an, den ein `catch` nimmt (Grund `thrown`) - additiv seit 1.12.2026, ein älteres Programm antwortet `ok: false` (unbekannter Befehl). Derselbe Wurf hält einmal. Auch die Ausnahmen, die die Runtime selbst wirft (Index außerhalb, Division durch 0, ein Zugriff auf `undefined`, ein zerstörtes Objekt, ...), halten so, wenn ein `catch` sie nimmt (VM und nativ); eine, die nichts nimmt, hält nur einmal, als `unhandled` |
| `profile` | `on` (bool, Standard true) | `ok`; ab jetzt zählt das Programm seine Zeilen (neu von vorn), `on: false` hört auf - die Zählung kommt mit dem Ende (`profile`) |
| `hello` | - | `ok`; danach das `hello` noch einmal (`again: true`) und ein `stopped entry`, falls der Hauptthread noch dort steht - siehe "Transport", späte Verbindung |
| `detach` | - | alle Threads laufen weiter, die Haken sind aus, die Verbindung wird geschlossen |

`continue`/`step` auf einen Thread, der wegen `unhandled` steht (ohne `resume`): die Ausnahme geht ihren Weg wie ohne Debugger (Programm- bzw. Threadende,
`catch threads`).

### Werte (V)

```json
{"name": "count", "kind": "int", "display": "3", "ref": "l:1:0:2"}
{"name": "p", "kind": "object", "class": "Point", "display": "Point", "ref": "l:1:0:3", "expandable": true}
{"name": "xs", "kind": "array", "length": 3, "display": "Array[3]", "ref": "g:1", "expandable": true}
```

* `kind`: `int`, `float`, `bool`, `string`, `char`, `undefined`, `object`, `array`, `buffer`, `lambda`, `pointer`.
* `display`: für alles außer `object`/`array` der Text wie `Value.ToString()` der VM (Zahlen mit Einheit, `True`/`False`, der Name eines Enum-Werts,
  `undefined`, `<lambda>`, ...); ein String ist sein Text (ohne Anführungszeichen, höchstens 4000 Zeichen, dann `...` und `"truncated": true`).
  `object`: der Klassenname (ein zerstörtes Objekt: `<destroyed>`), `array`: `Array[n]`. Der Agent ruft **nie fire-Code** zum Anzeigen auf (kein `ToString()`).
* `expandable`: ein Objekt mit Feldern oder ein nicht leeres Array.
* `ref`: ein **Pfad** zum Wert (für `expand` und `set`), den der Debugger nicht deutet: `l:THREAD:SCOPE:INDEX` (Variable INDEX der Ebene SCOPE von `scopes`),
  `t:THREAD` (`this`), `g:SLOT` (globale Variable), `T:THREAD:INDEX` (eigene Variable eines fire-Threads), dahinter je Stufe `/N` (Feld N bzw. Element N).
  Von `evaluate` auch `F:THREAD:FRAME:SCOPE:INDEX` und `h:THREAD:FRAME` (Variable und `this` eines äußeren Rahmens), `S:INDEX` (ein statisches Feld). Ein Wert,
  den ein Ausdruck errechnet (`a + 1`, `x.Length`, ein Literal), hat **kein** `ref`: er lässt sich weder aufklappen noch setzen. Der Pfad wird bei jedem `expand`/`set` neu vom Anfang
  gelesen - ein Wert, der inzwischen verschwunden ist, ergibt `ok: false`, nie einen Absturz. Ein `l:`/`t:`-Pfad gilt nur, solange der Thread an derselben
  Stelle steht.

### Werte setzen

`value` ist ein Literal: eine ganze Zahl (`42`, `-1`), eine Fließkommazahl (`2.5`, `1e3`), `true`/`false`, `undefined`, ein String in Anführungszeichen
(`"text"`, mit `\"`, `\\`, `\n`, `\t`). Eine Zahl behält die Einheit des alten Werts. Der angehaltene Thread führt das Setzen selbst aus (Referenzzählung,
Besitz wie eine Zuweisung im Programm): eine Variable und ein Array-Element werden direkt gesetzt, ein Feld über den Setter des Felds, wie die Klasse selbst
es zuweisen würde (die deklarierte Art wird geprüft, Probes hören die Änderung). Eine Ausnahme dabei ist `ok: false` mit ihrer Meldung; das Programm sieht sie
nicht und steht weiter an derselben Stelle. Die Antwort `value` ist der Wert danach.

## Ausdrücke (`evaluate`, die Bedingung und die Meldung eines Haltepunkts)

Ein Ausdruck wird **im Agenten** gelesen und ausgewertet, in einem Durchgang (rekursiver Abstieg, kein Baum, keine Tabellen; `fire_debug.h`, für die VM in C
derselbe Code - `vm_debug.c` zeigt ihm die Rahmen der VM wie die eines nativen Debug-Builds). Er **ändert nichts** am Programm: der Agent ruft keinen fire-Code auf,
legt nichts auf dem Heap des Programms an, fasst keinen Referenzzähler an und wirft keine Ausnahme ins Programm. Was nur mit einem davon ginge, ist ein Fehler des
Ausdrucks. Die Teilmenge:

```
or      := and { '||' and }                       (kurzgeschlossen: die rechte Seite wird nur gelesen, wenn sie nötig ist)
and     := eq { '&&' eq }
eq      := rel { ('==' | '!=') rel }
rel     := add { ('<' | '<=' | '>' | '>=') add  |  'is' 'alive'  |  'is' 'of' Name { '.' Name }  |  'is' 'in' Unit  |  'is' ('from' | 'under') add }
add     := mul { ('+' | '-') mul }
mul     := unary { ('*' | '/' | '%') unary }
unary   := ('-' | '!') unary | post
post    := primary { '.' Name | '[' or ']' }
primary := Number [Unit] | String | 'true' | 'false' | 'undefined' | 'this' | Name | Class '.' Name | '(' or ')'
Number  := Int | Float
```

* **Literale**: ganze Zahlen (dezimal, `0x..`), Fließkommazahlen (`2.5`, `1e3`), Strings in Anführungszeichen (`\"`, `\\`, `\n`, `\t`), `true`, `false`,
  `undefined`. Eine Zahl mit Einheit (`5cm`, additiv seit 1.12.2026): eine Einheit, die das Programm kennt, nach ihrem Zeichen (oder Namen); eine, die es
  nicht kennt, ist ein Fehler ("unknown unit 'zz'"), eine mit Umrechnungsfunktion oder Offset (dB, °C) wird nicht ausgewertet.
* **Namen**, in dieser Reihenfolge: die Variablen der Ebenen des Rahmens (innerste zuerst, Parameter auf der Ebene der Funktion), die Felder von `this`, die
  eigenen Variablen der obersten Ebene eines fire-Threads, die globalen Variablen; dann `Klasse.feld` - ein **statisches Feld** (unter dem Namen der Klasse, die es
  deklariert, oder einer, die von ihr erbt: `Abgeleitet.feld` - additiv seit 1.12.2026). `this` ist das `this` des Rahmens.
* `a.b`: ein Feld eines Objekts (nach dem Namen in der Tabelle der Klasse); `Length`/`length`/`Count` eines Arrays, eines Strings, eines Buffers; `Count` einer
  `List`, eines `Dictionary`, eines `HashSet` (ihr Feld `count`). Eine Property mit Code und eine Methode werden nicht ausgewertet.
* `a[i]`: ein Element eines Arrays, ein `char` eines Strings, ein Byte eines Buffers, ein Element einer `List` (bis `Count`), der Wert eines `Dictionary` zum
  Schlüssel (gleiche Art, `==` wie unten; ein `IEquatable`-Schlüssel nach seiner Referenz). Ein Indexer mit Code wird nicht ausgewertet.
* `-`, `+`, `*`, `/`, `%` auf Zahlen (die Operationen der Runtime: dieselben Ergebnisse wie im Programm). Einheiten: `+`, `-`, Vergleiche und `==` mit gleicher
  oder verträglicher linearer Einheit (`1m + 50cm`), `*` und `/` nur mit einer Seite ohne Einheit; Einheiten mit Umrechnungsfunktion (dB, Offsets) nicht.
  Eine ganzzahlige Division durch 0 ist ein Fehler. **Strings verketten** (additiv seit 1.12.2026): `+` mit einem String auf einer Seite ergibt einen
  String; die andere Seite ist ihr Text, wie das Programm ihn schreibt (eine Zahl mit ihrer Einheit, `True`/`False`, ein `char`, `undefined`, der Name
  eines Enum-Werts); ein Objekt, ein Array, ein Lambda nicht (ihr `ToString()` ist Code: "the text of an object is not evaluated"). Das Ergebnis ist ein
  String des Ausdrucks, nicht des Programms (kein `ref`).
* `<`, `<=`, `>`, `>=` auf Zahlen, `char`s und Strings (ordinal); `==`, `!=` wie die Sprache (`1 == 1.0`; Strings nach ihrem Text; Objekte, Arrays, Buffer nach
  ihrer Referenz; verschiedene Arten sind ungleich).
* `!`, `&&`, `||` nehmen nur `bool` (sonst ein Fehler: "a condition must be a bool, not int") - und `undefined`, dreiwertig wie die Sprache (SPEC 5.10.1:
  `!undefined` ist `undefined`, `undefined && false` ist `false`, `undefined || true` ist `true`, sonst `undefined`). Eine Bedingung eines Haltepunkts, die
  `undefined` ist, hält nicht an (wie ein `if`).
* `x is alive` wie die Sprache (`false` für `undefined` und ein zerstörtes Objekt, Array, Buffer); `x is of T`: `T` ist eine Klasse (die Kette der Klasse:
  `DbgClass.isa`, vom Generator bzw. der VM; eine generische auch ohne ihre Typargumente, ein Name auch ohne seinen Namensraum), eine **Schnittstelle**
  (additiv: `isa` nennt nach den Klassen der Kette deren Schnittstellen) oder `int`, `float`, `bool`, `string`, `char`, `class`. `is of` auf einem zerstörten
  Objekt ist ein Fehler (in der Sprache die `DestroyedException`).
* `x is in Einheit` (additiv): die Einheit von `x` ist verträglich (eine Zahl ohne Einheit, ein Wert, der keine Zahl ist: die Einheit 0), wie `IsInUnit`
  der VM; die Einheit nach ihrem Zeichen, eine, die das Programm nicht kennt, ist ein Fehler. `x is from y`, `x is under y` (additiv): die Besitzkette, wie
  sie ist (`isFrom` der Runtime; `y` muss ein Objekt sein, sonst ein Fehler).
* **Abgelehnt** (ein Fehler mit diesem Text): ein Aufruf - "calls are not evaluated" -, eine Zuweisung (`=`, `+=`, ...), `++`/`--`, `new`, ein Lambda (`func`,
  `=>`); eine Property mit Code, ein Indexer mit Code, eine Einheit mit Umrechnungsfunktion. Etwas, das der Build weggelassen hat (ein Debug-Build strippt wie
  ein Release-Build, NATIVE_BACKEND.md "Größe des Programms"): "Phantom.y is not in the program (stripped) - build with --keep-all" (eine Klasse, die das
  Programm nie erreicht, ein statisches Feld; `DbgProgram.stripped`). Weitere Fehler: ein unbekannter Name ("unknown name 'x'"), ein Feld, das es nicht gibt, die falsche Art, ein Index außerhalb
  ("index 7 out of range (length 3)"), ein Schlüssel, der fehlt, ein zerstörtes Objekt, ein Syntaxfehler ("unexpected ')'"). Höchstens 6 Ebenen von Klammern,
  Indizes und einstelligen Operatoren; höchstens 512 UTF-16-Einheiten Strings je Ausdruck.
* Das Ergebnis ist ein V wie die der anderen Befehle (`kind`, `display`, `class`, `expandable`), mit `ref`, wenn der Wert einen Pfad hat (eine Variable, ein Feld,
  ein Element - auch durch eine `List` und ein `Dictionary` hindurch: der Pfad geht durch ihre Felder), sonst ohne.

### Bedingte Haltepunkte

Ein Eintrag von `breakpoints` darf als drittes Element ein Objekt haben:

| Feld | Bedeutung |
|---|---|
| `condition` | ein Ausdruck: der Thread hält nur an, wenn er `true` ist |
| `hitCount`, `hitOp` | die Treffer (Betreten der Zeile mit wahrer Bedingung) werden gezählt; er hält an, wenn sie `== N` (`hitOp` `eq`, Standard), `>= N` (`ge`) oder ein Vielfaches von N (`mod`) sind |
| `log` | eine Meldung mit `{ausdruck}`: statt anzuhalten sendet der Thread das Ereignis `log` und läuft weiter (ein Ablaufverfolgungspunkt) |
| `near` | `true`: hat die Zeile keinen Code, gilt die nächste Zeile der Quelle, die welchen hat (gibt es keine: die Zeile selbst) - *Run to Cursor* von spark; ohne `near` hält ein Haltepunkt auf einer Zeile ohne Code nie |

Der **Thread selbst** wertet aus, wenn er die Zeile betritt (keine Nachricht an den Debugger, solange die Bedingung falsch ist; die VM macht dafür ihre Rahmen
für den Agenten wie zu einem Halt). Eine Bedingung, die sich nicht auswerten lässt (oder kein `bool` ist), **hält an** und nennt den Grund im `stopped`
(`"conditionError": "unknown name 'n'"`), wie andere Debugger. Die Zählung gehört dem Haltepunkt: ein neues `breakpoints` mit demselben Haltepunkt (Quelle, Zeile,
Bedingung, Zählung, Meldung gleich) behält sie, ein geänderter beginnt bei 0. Ein deaktivierter Haltepunkt wird nicht geschickt (spark).

## Semantik (wie die VM)

* **Haltepunkte** zählen beim **Betreten** einer Zeile: wenn sich die Position (Quelle, Zeile) des Threads ändert, auch wenn ein Aufruf in die Zeile
  zurückkehrt, aus der er kam - nicht auf der Zeile, auf der `continue` beginnt. Jeder Thread merkt sich seine letzte Position selbst (`RunUntilBreakpoint`
  der VM beginnt mit `last = CurrentLocation`).
* **`step line`** hält an, sobald die Zeile eine andere ist und die Aufruftiefe nicht größer als am Anfang (`VM.StepLine`, verglichen wird nur die Zeile);
  **`into`** bei jeder anderen Zeile oder Tiefe (`VM.StepInto`); **`out`**, sobald die Tiefe kleiner ist (`VM.StepOut`).
* Was die VM **verschachtelt** ausführt (Getter und Setter von Properties, Destruktoren, Operatoren, `GetIndex`/`SetIndex`, `ToString()` bei der Umwandlung in
  Text, Standardwerte von Parametern, die Umrechnungen von Einheiten, Lambdas, die ein Native aufruft), ist für Haltepunkte und Schritte unsichtbar: es läuft
  als Teil der Zeile, die es auslöst.
* Ein angehaltener Thread hält **nur sich** an; die anderen laufen weiter (wie die Threads der VM in spark). `pause` ohne `thread` hält alle an,
  `continue` ohne `thread` lässt alle weiterlaufen.
* `pause` greift an der nächsten Zeile, die der Thread betritt (die VM: nach höchstens 256 Instruktionen); ein Thread in einem langen Native (`Sleep`, Lesen)
  hält erst danach an.
* **Unbehandelte Ausnahmen**: eine Ausnahme, die kein `catch` des Threads nehmen würde, hält den Thread an der Stelle des `throw` an, bevor etwas
  abgerollt wird (wie `PauseOnUnhandled`).
