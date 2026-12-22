# Roadmap: fire in fire

> **Stand 22.12.2026:** Die C#-Implementierung ist aus dem Repository entfernt (`src/`, `fire.sln`: die C#-VM mit M1, das C#-forge mit `fire.Native` und der
> C#-ember mit M3, zuletzt das C#-spark mit `fire.Testing` und `fire.Benchmarks`). forge ist C (`native/forge`), die VM ist C (`native/vm`), spark und ember sind
> fire (`tools/spark`, `tools/ember`). Die Abschnitte unten sind über die Zeit entstanden und nennen an vielen Stellen C#-Dateien (`src/...`, `*.cs`)
> und `fire.Testing`: das ist der Stand ihres Datums. Der Code dazu steht heute in `native/forge`, `native/vm`, `packages/` und `tools/`.

Ziel: ember, forge und spark in fire neu schreiben und nativ bauen. Diese Liste sammelt, was dafür in der Sprache, der Standardbibliothek und
dem nativen Backend fehlt, und legt die Reihenfolge fest. Die kleineren Punkte der Sprache stehen weiter in [language/roadmap.md](language/roadmap.md).

**Geändert (Entscheidung des Benutzers):** forge und die VM werden C statt fire und sind als Package einbindbar; spark (und voraussichtlich ember) werden fire - [ROADMAP_C_PORT.md](ROADMAP_C_PORT.md); der Plan für spark: [ROADMAP_IDE.md](ROADMAP_IDE.md).

Leitlinien:

* **Packages bleiben Code-only.** Binäres entsteht nur beim Bau auf dem eigenen Rechner (Cache), nie im Package.
* **Neuer nativer Code wird in C geschrieben** (gegen `native/runtime/fire_rt.h`), nicht mehr in C++.
* VM und nativ verhalten sich gleich; jedes Feature bekommt Tests in beiden Engines (die Fälle unter `tests/cases`, `forge conformance`; bis 22.12.2026 das C#-Testprogramm `fire.Testing`).

## Reihenfolge

| Phase | Punkt | Hängt ab von | Warum an dieser Stelle |
|---|---|---|---|
| - | ~~[Lambdas: Captures nur mit `taking`/`handover`, Globals per `taking`, `on` läuft auf dem Ziel](ROADMAP_TASKS.md#step-8---captures-only-with-a-word-globals-by-taking-on-runs-on-its-target-next-decided-by-the-user)~~ (umgesetzt) | Tasks 1-7 | Entscheidung des Benutzers: ein Lambda hält nur Eigenes oder läuft beim Besitzer seines Ziels - die Sprache wird rund |
| 0 | ~~[Native-C-Port (Kern)](#0-native-c-port-kern)~~ (umgesetzt) | - | Debugging, binäre Libraries und alle neuen Natives bauen auf der Runtime auf; sonst doppelt |
| 1 | [Echte Enums, Flag-Enums als Attribute](#1-echte-enums) | 0 | Compiler, Typprüfer, VM, Generator; `Owns` für die Container braucht sie |
| 1 | [Benannte Argumente](#2-benannte-argumente) | - | `new Dictionary<K, V>(Owns.All)` liest sich besser mit Namen; allgemein nützlich |
| 1 | [Dictionary / HashSet, `Owns`](#3-dictionary--hashset-besitz-mit-owns) | 1 (Enums) | Prelude in fire, ein Hash-Native |
| 2 | [Argumente und Umgebung](#4-kommandozeilenargumente-und-umgebungsvariablen) | 0 | klein; Voraussetzung für jede CLI (ember, forge) |
| 2 | [Prozesse](#5-prozesse-starten-pipes-exitcodes) | 0 | forge ruft den C-Compiler, spark ruft forge und git |
| 3 | [SHA-256](#6-sha-256) | 0 | ember prüft Downloads |
| 3 | [Zip / Deflate](#7-zip--deflate) | 0, 6 (CRC/Hash-Infrastruktur) | `.fpk` ist ein Zip |
| 4 | [Debugging nativer Builds](#8-debugging-nativer-builds-variante-b) | 0 | Runtime-Agent in C, Haken im Generator |
| 5 | [Binäre Libraries und dynamisches Laden](#9-binäre-libraries-und-dynamisches-laden) | 0, 8 (Debug-Tabellen pro Modul) | größter Umbau des Generators (getrennte Übersetzung) |
| 6 | [Clipboard, Drag & Drop](#10-clipboard-drag--drop) | 0 | Plattformschicht und VM-Seite |
| 6 | [Ungenutzten Code weglassen](#11-ungenutzten-code-weglassen) (A-C und die Stufen 0-3 umgesetzt) | 0; mit 5 abstimmen | Bauzeit und Größe nativer Programme (ein minimales `ui`-Programm: 7,85 MB C vorher, 2,29 MB nach Phase A-C, 2,76 MB heute in Stufe 3) |
| 6 | [Bau-Reihenfolge der Quellen von Paket-Natives](#12-bau-reihenfolge-der-quellen-von-paket-natives) | 9 | ein Paket mit Headern, die einander brauchen, hängt heute an der Reihenfolge seiner Liste |
| 6 | [UI-Markup: fehlende Eigenschaften](#14-ui-markup-fehlende-eigenschaften) | - | klein; `.fxml` ist der Hauptweg für Oberflächen, dort fehlen ToolTip, Cursor und Drag & Drop |
| 6 | [FXML rework: derived schema, custom elements, any root](ROADMAP_FXML.md) | 14 (partly replaces it), 22 (renames interact with the derivation) | Parse/Bind/Emit instead of one table-driven generator; own classes usable as elements; schema derived from annotated UI code |
| 0 | ~~[Arrays statt Byte-Puffer an Natives](#15-arrays-statt-byte-puffer-an-natives)~~ (umgesetzt) | - | **Absturz** (Segfault) der VM bei einem häufigen Fehler; vor allem anderen |
| 7 | [Mess-Werkzeug für Größe, Speicher und Typisierung](#17-mess-werkzeug-für-größe-speicher-und-typisierung) | 11, 13 | Entscheidungen über kleine Ziele (DOS: 640 KB) auf Zahlen statt Schätzungen stützen |
| 7 | [Kleine und alte Ziele](#13-kleine-und-alte-ziele) (Zeigerarten, typisierte Arrays, `#intwidth 32` umgesetzt) | 0, 9 | Mikrocontroller, DOS, Win 3.x, Win9x, NT 3.51-XP: Speicher pro Wert, Breiten, neue Plattformen |
| 8 | [Scene3D für Spiele](#16-scene3d-für-spiele) | 13 (Ziele, Breiten), 11 (Weglassen) | Spiele bis hinunter auf DOS: Größe zuerst, dann Terrain, Modelle, Animation, Effekte, Physik |
| 3 | ~~[Volle Qualifikation mit dem Importnamen](#18-volle-qualifikation-mit-dem-importnamen)~~ (umgesetzt) | - | zwei Bibliotheken mit derselben Klasse auf oberster Ebene (spätestens bei JSON) sind heute nicht auseinanderzuhalten |
| 4 | ~~[Arrays mit jedem Typ](#19-arrays-mit-jedem-typ)~~ (umgesetzt) | 13 (typisierte Arrays) | ein Array soll mit allen Typen funktionieren, auch mit `defined`: Klassen, Interfaces, Records, string, Enums, Lambdas, Typparameter |
| 6 | [Öffentliche Member in PascalCase, paketweise](#22-öffentliche-member-in-pascalcase-paketweise) | - | Stil-Konvention (Entscheidung des Benutzers): die Prelude, die Exceptions, `ui.docking`, `http`, `data`, `circuits`, `ui.code`, `markdown`, `ui`, spark, ember und die kleinen Pakete sind umgestellt (die letzten Reste `ticks`, `SystemTheme` ... am 13.12.2026) |
| 6 | [Reflection: lange Namen, JSON-Tabellen](#23-reflection-lange-namen-json-tabellen) | - | ~~ein Grenzfall der Namenssuche (Korrektheit)~~ (erledigt) und später eine globale Einstellung für die Größe |
| 0 | ~~[Prüfung über Modulgrenzen (E6003)](#24-prüfung-über-modulgrenzen-e6003)~~ (umgesetzt) | - | ein Paket im Store, das älter ist als die Bibliothek, die es benutzt, ließ den Bau durch und scheiterte erst zur Laufzeit (`MissingMemberException`) |
| 9 | [Id-Tabellen der Framebuffer, Renderer und Fonts poolen](#27-id-tabellen-der-framebuffer-renderer-und-fonts-poolen-ganz-hinten) | - | **ganz hinten:** Entscheidung des Benutzers (Dezember 2026) - jeder geöffnete Popup, jedes Menü und jeder Dialog behält einen Slot (8 Byte je Tabelle), nie je Frame; erst für Programme, die Monate laufen, relevant |

**Arbeitsreihenfolge (Entscheidung des Benutzers, nach Tasks Schritt 8):**

1. [Arrays statt Byte-Puffer an Natives](#15-arrays-statt-byte-puffer-an-natives) vervollständigen.
2. Der Rest der laufenden Arbeitsliste: Ebene 2 (typisierte Locals und Felder als C-Typen, 13.9), ~~Besitz ohne Aufruftiefe (`TakeTo` mit C-ABI)~~,
   ~~schlankere Konstruktoren~~ (beide erledigt, 13.9), ~~weniger Value-Kopien (Alias-Slots, dann Zeiger-Argumente/Ergebnisse)~~ (umgesetzt, 13.9), spark: CPU-Last im Leerlauf und der FPS-Einbruch von scene3d.
3. Die kleinen Punkte aus [Kleine und alte Ziele](#13-kleine-und-alte-ziele) ("Dazwischen, klein").
4. Die Reste aus Generator, Linkage und Größe (Abschnitte 9, 11, 12, 17) - nur, was wirklich Vorteile bringt.
5. UI zuletzt (Abschnitte 10 und 14).

Die neuen Ziele (bios32, efi-x64, win32-legacy, weitere Boards, Grafik alter Hardware) können parallel laufen, sobald die Basis (1-3) weit genug
ist; der HTTP-Server ([ROADMAP_HTTP.md](ROADMAP_HTTP.md)) läuft parallel bei jemand anderem.

Nach Phase 3 wäre **ember** in fire schreibbar (der erste Härtetest), nach Phase 5 **forge**, nach Phase 6 (plus VM/Debugger in fire, Code-Editor-Control) **spark**.
Der Plan für spark in fire: [ROADMAP_IDE.md](ROADMAP_IDE.md).

### Warum der C-Port zuerst

Doppelt geschrieben würde ohne ihn:

* der **Debug-Agent** (Runtime) und seine Tabellen (Generator) - einmal gegen `fire_rt.hpp`, dann noch einmal gegen `fire_rt.h`;
* die **getrennte Übersetzung** für binäre Libraries - sie legt fest, was in welcher Übersetzungseinheit steht, und die Grenze ist eine C-ABI;
* jeder **neue Native** (Prozesse, Argumente, SHA-256, Zip, Clipboard) - er würde in C++ gegen die alte Runtime entstehen und müsste portiert werden.

Unabhängig davon sind Enums und Dictionary/HashSet (Compiler und Prelude); sie können parallel laufen.

Nicht Teil von Phase 0 ist die Portierung der bestehenden C++-Natives der Packages (~25k Zeilen in `packages/*/native` und `native/platform/std`): sie kompilieren
weiter als C++ gegen `fire_rt.h` (das als C++ in `extern "C"` + `namespace fire` übersetzt) und werden nach und nach portiert.

## 0. Native-C-Port (Kern)

Stand (Branch `native-c`): **umgesetzt**. Der Generator erzeugt C11 (`fire_program.c`) gegen `fire_rt.h`; `fire_rt.hpp` ist entfernt.

1. ~~Der Generator erzeugt C gegen `fire_rt.h`~~ - Catch-Blöcke sind eigene Funktionen mit dem Frame ihrer Funktion, Sections und Aufruftiefe explizit,
   `fire_init()` statt statischer Initialisierung ([Natives Backend (AOT): fire -> C](spec/NATIVE_BACKEND.md), "C statt C++").
2. ~~JSON und Reflection nach C~~ - `fire_json.h` (die Engine in C), die Reflection-Tabellen ohne C++.
3. ~~Package-Natives als eigene Übersetzungseinheit~~ - `fire_natives.cpp` mit `fire_rt_cpp.hpp`, Aufrufe über `fire_nat_N` (C-Linkage).
4. ~~VM-Seite~~ - die Bibliotheken der Packages für die VM bauen gegen `fire_rt.h` (als C++, `FIRE_LIBRARY`).
5. ~~Toolchain~~ - C-Compiler für das Programm (aus dem C++-Compiler abgeleitet, oder `cCompiler`/`cStd`), C++ nur mit Natives; ESP-IDF-Komponent mit
   beiden Dateien; der FreeRTOS-Simulator ist C.
6. ~~`fire_rt.hpp` entfernen~~.

Geprüft: die Testsuite unter Linux (gcc 13, AddressSanitizer/UBSan) - native Fälle wie vor dem Umbau, gcc und clang ohne Warnungen (`-Wall -Wextra`, clang
auch `-pedantic`), FreeRTOS-Fälle auf dem Simulator. Benchmarks vorher/nachher ([Natives Backend (AOT): fire -> C](spec/NATIVE_BACKEND.md), "Benchmarks vor und nach dem C-Port"): der Programmstart
ist als C gut 0,5 ms kürzer, die Rechenzeit gleich oder bis 20 % besser ; `method` war durch den Zugriffsschutz knapp 4x langsamer (`this.count`
über `gf_count`/`sf_count`) - behoben: ein privates Feld wird direkt gelesen und geschrieben, wenn der Zugriff schon beim Übersetzen erlaubt ist; ebenso private/geschützte Methoden und Properties. Die Zugriffsregeln entscheidet der Typprüfer, wo die Klasse des Objekts bekannt ist (`TC012`, auch lax ein Fehler); zur Laufzeit geprüft werden nur noch `any` und die Reflection. Aufrufe über ein Interface brauchen keine Prüfung: die Implementierung eines Interface-Mitglieds muss öffentlich sein (`E4063`), nativ gehen sie an einen eigenen Verteiler ohne Aufruferklasse. Interfaces haben Properties (`int ReadTimeout { get; set; }`, implementiert von einer öffentlichen Property, `E4064`/`E4065`/`E4066`, `TC016`) und erweitern andere Interfaces (`interface IConnection : IO.IStream`, Zyklen `E4068`) - VM und nativ gleich, auch über Module und Plugins (SPEC 8.5); `Net.IConnection` nutzt beides. Ein Mitglied, das ein Interface-Typ (samt seinen Basis-Interfaces) nicht deklariert, ist `TC008` wie bei einer bekannten Klasse (lax Warnung, strikt Fehler; die Besitz-Methoden `TakeTo`/`TakeLocal`/... gehen immer, der Cast `x!Klasse` erreicht den Rest); `Type.Interfaces` der Reflection listet alle Interfaces, die die Klasse erreicht (auch über Basisklassen und Interface-Vererbung, volle Namen), `Type.DeclaredInterfaces` nur die genannten - VM und nativ gleich, auch Module und Plugins. Der Typ einer implementierenden Property wird voll mit dem des Interfaces verglichen (`E4066`: Klassen, Interfaces, Enums, Arrays, Typargumente, Lambdas, `defined` - der Getter darf Spezielleres geben, der Setter Allgemeineres nehmen; SPEC 8.5). Emscripten (6.0): ein Programm unter node und ein Fenster im Browser (Testgruppe `packer`). Offen: MSVC und
macOS sind hier nicht installiert. ESP32: mit ESP-IDF 5.5 gebaut (ohne Warnung) und im Emulator von Espressif (QEMU) ausgeführt - Ausgabe wie in der VM;
auf echter Hardware noch nicht.

Danach: ~~die Natives der Standard-Packages in C~~ - **umgesetzt**: process, time, io, net, tls (OpenSSL, mbedTLS, SChannel), gpio, i2c, spi, usb, wifi,
devices, audio, tracker, graphics und windows sind C99 (`"language": "c"` im Manifest), ihre Plattformschichten ebenso (`native/platform/std/fire_<teil>_c.h`).
Ein Programm mit diesen Packages ist reines C und lässt sich mit TinyCC bauen (`--toolchain tcc`). Auch die 3D-Engine `scene3d` ist C99 (Branch `scene-c`:
derselbe Software-Renderer, bytegleiche Bilder wie vorher, dazu ein optionaler Hardware-Renderer über Vulkan, [3D scenes](graphics/3d.md) "Hardware"), und der Simulator
`circuits` (Branch `circuits-c`: derselbe Kern, jede Rechnung in derselben Reihenfolge - die Ausgaben der Tests sind bytegleich, auch ungerundet). Kein
Standard-Package braucht mehr C++; `fire_rt_cpp.hpp` und `fire_platform.hpp` bleiben für Packages, die ihre Natives in C++ schreiben. Geprüft: die Testsuite (VM == nativ, ASan/UBSan),
die Fälle der Packages zusätzlich mit TinyCC und - wo möglich - für Windows (MinGW) unter Wine; ESP32/FreeRTOS nur mit Ersatz-Headern übersetzt.

## 1. Echte Enums

Ein Enum-Wert trägt zur Laufzeit seinen Enum-Typ (VM: der Wert ist ein `Int`, der statt einer Einheit seinen Typ hält; nativ: die Typ-Id in `Value.reserved`).
Wie in C# ist ein Enum **kein `int`**:

* `print(c)`, `c.ToString()` und `"" + c` zeigen den Namen (ein Wert ohne Mitglied: die Zahl); `Color c` ist ein deklarierter Typ, `c is of Color` geht,
  `c is of int` ist `False`.
* Umwandeln mit `!`: `c!int` gibt die Zahl, `5!Color` den Enum-Wert. `Color c = 5` und `int i = c` sind Warnungen des Typprüfers (lax) bzw. Fehler (strict).
* Rechnen (`c + 1`) ergibt ein gewöhnliches `int`; Vergleiche (`==`, `<`) gehen mit Werten desselben Enums und mit Zahlen.
* `switch` über ein Enum ohne `default` warnt bei fehlenden Mitgliedern.
* Die Helfer `Color.Name(v)`, `Color.Parse(text)`, `Color.IsDefined(v)` bleiben; `Color.Values()` gibt alle Mitglieder.

### Flag-Enums als Attribute

`flag enum Test { a = 1, b = 2 }` deklariert ein Flag-Enum: seine Werte lassen sich verknüpfen (`Test.a | Test.b` ist wieder ein `Test`, `ToString()` zeigt
`a, b`), `value.HasFlag(Test.a)` prüft ein Flag. Vor allem ist ein Flag-Enum ein **Attribut** - in der Schreibweise der bestehenden Attribute:

```fire
flag enum Test { a = 1, b = 2 }

[Test a]
[Test b]            // oder [Test a, b]: die Flags sammeln sich
class Sensor { ... }
```

An Klassen (neu), Methoden, Feldern und Properties. Reflection prüft die Flags: `member.HasFlag(Test.a)`, `Type.Of(obj).HasFlag(Test.a)`, der ganze Wert mit
`member.Flags(Test.a)` oder `member.Flags("Test")` (das Enum über ein Mitglied - das Ergebnis ist ein Wert des Enums - oder über seinen Namen - dann eine Zahl; `0`, wenn das Attribut fehlt).

Stand: umgesetzt (VM und nativ), dokumentiert in [Enums](language/10-enums-and-namespaces.md).

## 2. Benannte Argumente

`f(1, name: "x", ownsValues: true)` - für Methoden, Konstruktoren, Erweiterungen und Lambdas mit bekannter Signatur. Positionale Argumente zuerst, dann benannte in
beliebiger Reihenfolge; ausgelassene Parameter nehmen ihren Standardwert (Standardwerte gibt es schon). Die Überladungswahl berücksichtigt die Namen; ein Name, den
kein Parameter hat, oder ein doppelt gesetzter ist ein Fehler beim Übersetzen. VM und nativ; das Editor-Completion schlägt die Namen vor.

## 3. Dictionary / HashSet, Besitz mit `Owns`

* `Dictionary<K, V>` (`Add`, `Get`/`this[k]`, `TryGet`, `ContainsKey`, `Remove`, `Keys`, `Values`, `Count`, `foreach` über Paare) und `HashSet<T>` im Prelude.
* Gleichheit und Hash: `string`, Zahlen (mit Einheit: nach Wert, wie `==`), `char`, `bool`, Enums; Objekte nach Identität, außer die Klasse hat
  `bool Equals(other)` und `int GetHashCode()`. Ein Native für den Hash (VM und C-Runtime), die Tabelle in fire.
* Besitz über ein Enum im Konstruktor: `new Dictionary<string, Node>(Owns.All)`, `new List<Node>(Owns.Values)`.
  * `Owns.Explicit` (Standard, das bisherige Verhalten von `List`): der Container behält nur, was ihm mit `take` übergeben wird (`dict.Add(key, take node)`).
  * `Owns.Keys`, `Owns.Values`, `Owns.All`: der Container übernimmt jeden Schlüssel bzw. Wert, der hineinkommt, und zerstört ihn, wenn er herausfällt (`Remove`,
    Überschreiben, `Clear`) - außer er wird vorher herausgenommen (`var n = take dict.Take(key)`).
  * Bei `List` und `HashSet` gelten `Owns.Values`/`Owns.All` für die Elemente.
  * **Geändert** (Wunsch des Benutzers, ein Nachbau wuchs von 142 auf 846 MB): was dem Container gehört (`x is from this` - im Aufruf erzeugt, mit `take`
    oder `x.TakeTo(dict)` übergeben), wird bei `Remove`, `RemoveAt`, Überschreiben und `Clear` **immer** zerstört, auch mit `Owns.Explicit`; die Flags
    entscheiden nur noch, was der Container übernimmt. Fremde Objekte fallen nur heraus; `Take`/`TakeAt` geben ein eigenes dem Aufrufer.

Stand: umgesetzt (VM und nativ), dokumentiert in [Arrays und Listen](language/07-arrays-and-lists.md#dictionaries-and-sets-dictionaryk-v-hashsett). Abweichungen
vom Entwurf: Schlüssel mit eigener Gleichheit implementieren das Interface `IEquatable` (`Equals`, `GetHashCode`); die Anzahl ist wie bei `List` die
read-only Property `Count` (auf ein privates Feld); die Tabellen behalten die Reihenfolge des Einfügens (`foreach` ist so in VM und nativ gleich). `List` hat `TakeAt(index)`.

## 4. Kommandozeilenargumente und Umgebungsvariablen

* `Environment.Args` (string[] ohne den Programmnamen), `Environment.ProgramPath`, `Environment.Get(name)`/`Set`/`Variables`, `Environment.Exit(code)`
  (heute `terminate(n)`), `Environment.NewLine`, `Environment.Platform`.
* Nativ: `int main(int argc, char** argv)` im Generator, an die Runtime weitergereicht; auf Zielen ohne Prozess (ESP32) leere Argumente.
* VM: `forge run x.fire -- a b c` und ein Feld für Argumente in den Run-Einstellungen von spark (und im Projekt: `settings.arguments`).

Stand: umgesetzt - `Environment` im Prelude (VM und nativ; das Betriebssystem in der Plattformschicht: `fire_plat_eachArg`, `fire_plat_programPath`,
`fire_plat_getenv`/`setenv`/`envEach`, `fire_plat_name`), `forge run ... -- a b`, `settings.arguments`, *Run > Program Arguments...* in spark. In der VM
wirkt `Set` nur auf die Sicht des Programms (nicht auf spark/forge). Unter Windows kommen die Argumente aus `GetCommandLineW` (UTF-8, nicht die ANSI-Codepage).

## 5. Prozesse starten, Pipes, Exitcodes

* `Process.Start(file, args[], options)` mit `WorkingDirectory`, `Environment`, Umleitung von stdin/stdout/stderr (als `IO`-Streams), `WaitForExit()`
  (optional mit Timeout), `ExitCode`, `Kill()`, `Id`; `Process.Run(file, args)` als Kurzform, die die Ausgabe und den Exitcode liefert.
* Ein Ereignis pro Ausgabezeile (für die Ausgabe des Compilers in spark), ohne den Thread zu blockieren.
* POSIX: `posix_spawn` + `pipe`/`poll`; Windows: `CreateProcessW` + Pipes; kein Prozess auf Embedded-Zielen (`NotSupportedException`).
* Ein Paket `process` (Import `"process"`), Natives in C.

Stand: umgesetzt ([Processes:](stdlib/process.md)) - `Process.Run`/`Start`, `ProcessOptions` (Arbeitsordner, Umgebung, Umleitungen, `MergeError`), `ProcessStream` als
`IO.Stream`, `WaitForExit(timeout)`, `Kill`, `ExitCode`, `Id`, Zeilen als Ereignisse (`OnOutput`/`OnError`/`OnExit`, ausgeliefert von `Pump()`, ohne zu
blockieren). Die Natives sind - wie bei den anderen Standardpaketen - C99 (`fire_bridge_process.h`, `"language": "c"`; auch mit TinyCC), in der VM als Shared Library; POSIX mit `fork`/`execvp`
statt `posix_spawn` (der Arbeitsordner braucht sonst `posix_spawn_file_actions_addchdir_np`); Windows unter Wine geprüft.

## 6. SHA-256

Stand: **umgesetzt** ([Hash functions](stdlib/hash.md)) - Paket `hash`: MD5, SHA-1, SHA-256/384/512, CRC-32, Adler-32 und HMAC in reinem C (gegen die Testvektoren von
FIPS 180, RFC 1321/2202/4231 und gegen Python geprüft; VM, gcc und TinyCC gleich). Der Zustand eines Hashers ist ein Byte-Puffer des fire-Objekts (keine
Handle-Tabelle). Eine Anbindung an mbedTLS/OpenSSL gibt es nicht - die eigene Implementierung ist überall gleich und schnell genug.

Ursprünglicher Plan:

`Hash.Sha256(bytes | string | stream)` -> Bytes, `.ToHex()`; dazu `Crc32` (für Zip) und gleich `Sha1`/`Md5` für git und alte Formate.
Reines C ohne Abhängigkeiten (läuft auch auf dem ESP32); auf Zielen mit mbedTLS/OpenSSL optional deren Implementierung. Paket `hash`.

## 7. Zip / Deflate

Stand: **umgesetzt** ([Compression and Zip](stdlib/compression.md)) - Paket `compression`: Deflate/Inflate in eigenem C (streamfähig, gegen Python-zlib und mit 1500 kaputten
Strömen unter ASan geprüft; Größe wie zlib), `DeflateStream`/`GZipStream`/`ZLibStream`, Einmal-Funktionen, `Zip.Archive` lesen (Zip64, Datendeskriptoren,
CP437/UTF-8) und schreiben (auch streamend), Entpacken mit Schutz vor Pfaden außerhalb des Ziels. Zip64 auch beim Schreiben: Einträge über 4 GB (Zip64-Extra-Feld
im zentralen Verzeichnis, im lokalen Header bei bekannter Größe bzw. mit dem Parameter `zip64` von `CreateEntry` und bei `AddFile` großer Dateien, Datendeskriptoren mit
8-Byte-Größen), mehr als 65534 Einträge und ein zentrales Verzeichnis jenseits von 4 GB (Zip64-Endsatz mit Locator). Nur wo eine Zahl nicht passt - Archive
unter 4 GB bleiben bytegleich. Geprüft mit gesenkten Grenzen (Tests, VM == nativ) und einmal echt mit 4,3 GB (VM und nativ; `zipfile`, `unzip -t`).

Ursprünglicher Plan:

* `Compression.Deflate`/`Inflate` (Bytes und Streams), `GZip`.
* `Zip.Archive`: lesen (Einträge, `Open(name)` als Stream, `ExtractTo(folder)`), schreiben (`Add(name, bytes|stream|file)`, `CreateFromDirectory`),
  Zip64 lesen.
* Eigenes C (Inflate klein und robust gegen kaputte Archive, Deflate mit fester und dynamischer Huffman-Tabelle); keine externe Bibliothek, damit es
  überall gleich ist. Paket `compression`.

## 8. Debugging nativer Builds (Variante B)

Ein Debug-Agent im nativen Debug-Build, damit spark native Programme genauso debuggt wie die VM - auf jedem Ziel, ohne gdb/lldb.

Stand: **Generator, Runtime und Agent umgesetzt** (Punkte 1, 3, 4, 5 für TCP, stdio und die UART des ESP32, 6, 7; [Natives Backend (AOT): fire -> C](spec/NATIVE_BACKEND.md) "Zeilen des Programms im C" und "Debug-Builds",
Protokoll: [NATIVE_DEBUG_PROTOCOL.md](spec/NATIVE_DEBUG_PROTOCOL.md)); getestet gegen die VM (`NativeDebugTests.cs`). spark-Seite (2, 8) ebenfalls umgesetzt (`IDebugTarget`, `NativeDebugTarget`, Engine-Box, natives Run/Debug; Tests `FIRE_TESTS_ONLY=debugger`).
**ESP32 umgesetzt** (8.6): Transport UART gerahmt (CRC-16), 3 s Wartezeit, Standardeingabe durch den Agenten, spark baut/flasht über `idf.py` und debuggt bzw. zeigt die Konsole
über die serielle Schnittstelle ([Natives Backend (AOT): fire -> C](spec/NATIVE_BACKEND.md) "Ziel `esp32`: Run und Debug auf dem Board"); getestet unter QEMU, nicht auf einem echten Board. Offen:
WLAN (TCP auf dem Board), andere Chips (USB-Serial-JTAG der C3/S3) als eigene Ziele, wasm. Die serielle Schnittstelle, die Baudrate und der Ordner von ESP-IDF sind in spark einzustellen (Projekteigenschaften, Toolchain Settings; nicht von Hand durchgeklickt). Nicht getestet: `set` eines Felds mit Probes (die gibt es nur mit Reflection; geprüft ist der Setter mit der Prüfung
der Art); Windows nur mit MinGW unter Wine (nicht mit msvc auf einem echten Windows).

1. ~~**`#line`** im erzeugten C (alle Modi)~~: gdb/lldb und Absturzberichte zeigen fire-Zeilen (`"lineDirectives": false` schaltet es ab).
2. ~~**`IDebugTarget`** in spark~~ (umgesetzt): die ~20 Mitglieder der VM, die `DebugSession`, `DebugThreadContext` und die Panels benutzten, stehen hinter
   `IDebugTarget`/`IDebugThread` mit dem Wertemodell `DebugValue` (Name, Text, Art, Id, Kinder auf Anfrage) in `fire.Debugging`
   (`src/fire.Compiler/Debugging`); `VmDebugTarget` reicht die VM ohne Änderung des Verhaltens durch, dazu `set` (Local, Global, Element, Feld
   über Setter und Probes). Die Panels kennen keine `Value`/`ObjectInstance` mehr; Scope-Ansicht: Kontextmenü *Set Value...*.
   Tests: `FIRE_TESTS_ONLY=debugger`.
3. ~~**Generator**~~ (nur Modus `debug`): beim Wechsel der Zeile `if (FIRE_UNLIKELY(g_dbgArmed)) fire_dbg_line(&frame, src, line, scope);`,
   ein Debug-Frame pro Funktion auf einem Schatten-Stack (Funktion, Zeile, `this`, Adressen der Locals), statische Tabellen Scope -> Namen/Eltern-Scope,
   eine Tabelle der Globals, Reflection-Tabellen immer.
4. ~~**Agent**~~ in der Runtime (`fire_debug.h`, von `fire_rt.h` eingebunden): ein eigener Thread außerhalb der GIL; Befehle `pause`, `continue` (Haltepunkte als Bitmap je Quelldatei), `step line/into/out`,
   `scopes`, `globals`, `this`, `expand` (Objekt/Array/Liste), `trace`, `threads`, `set` (Wert setzen), `resume` (nach unbehandelter Ausnahme).
   Semantik wie die VM: ein Haltepunkt zählt beim **Betreten** der Zeile.
5. **Transport** (umgesetzt bis auf WLAN und wasm): Desktop TCP auf localhost (`FIRE_DEBUG=tcp:...`) oder gerahmt über stdio (`FIRE_DEBUG=stdio`, für Tests und
   FreeRTOS); ESP32 über die Konsolen-UART (mit der Programmausgabe gemischt: Rahmen `\x1EFD:json*crc16`, die anderen Zeilen sind Konsole bzw. Standardeingabe,
   3 s Wartezeit beim Start); später TCP über WLAN, wasm über `postMessage`. Protokoll: eine JSON-Nachricht pro Zeile.
6. ~~**Threads**~~: Anhalten aller Threads über die GIL; ein angehaltener Thread wartet ohne GIL (wie `Sleep`), damit `ContinueThread` einzelne Threads laufen lässt.
7. ~~**Unbehandelte Ausnahmen**~~: anhalten vor dem Abrollen, wenn kein Handler da ist; `resume` wie `TryResumeUnhandled` der VM.
8. ~~`NativeDebugTarget` in spark; *Run > Debug* mit der Engine `native` (und dem Ziel aus dem Projekt)~~ (umgesetzt, spark-Seite): `NativeDebugTarget`/`NativeDebugThread`
   sprechen das Protokoll ([Debug-Protokoll nativer Programme](spec/NATIVE_DEBUG_PROTOCOL.md)); spark lauscht, übergibt `FIRE_DEBUG`, nimmt eine Verbindung mit dem Token an. Engine-Box *VM/Native* neben der
   Modus-Box (gespeichert in `settings.engine`), natives *Run* (Release/Performance: Ausgabe ins Output-Panel) und *Debug* (Build mit `-O0 -g` nach `bin/<ziel>-dbg`),
   Stack-Panel bei nativ ausgeblendet ([Natives Backend (AOT): fire -> C](spec/NATIVE_BACKEND.md) "Ausführen und Debuggen aus spark"). Getestet gegen einen Schein-Agenten; Ende-zu-Ende-Test gegen einen
   echten Debug-Build, sobald die Runtime den Agenten hat. ESP32 (8.6): Ziel `esp32` + Run/Debug baut das ESP-IDF-Projekt in `bin/esp32-<modus>`, `idf.py build flash`,
   öffnet die serielle Schnittstelle (`port`/`baud` aus Projekt oder Ziel, sonst erkannt) - Debug über `SerialFramedTransport`, Run mit der Konsole im Output-Panel
   und einer Eingabezeile darunter. Ein fire-Thread zeigt in der Scope-Ansicht seine eigenen Variablen der obersten Ebene (`globals` mit `thread`). Offen: die
   Oberfläche ist nicht von Hand durchgeklickt, kein echtes Board.
9. ~~**Build-Fenster**~~ (umgesetzt): jeder Bau aus spark (F5 mit der VM, nativ, ESP32, Build, Pack) zeigt nach 0,5 s ein Fenster mit Phase, Fortschritt (die Library-Module
   von linkage `static`/`shared` gezählt, sonst unbestimmt) und Log, *Hide* (Fortschritt in der Statusleiste) und *Cancel* (Prozessbaum der Compiler beendet, nichts
   Halbes bleibt) - `BuildMonitor` ([Natives Backend (AOT): fire -> C](spec/NATIVE_BACKEND.md) "Fortschritt und Abbrechen"). Offen: das Fenster ist nicht von Hand durchgeklickt; `idf.py` abbrechen nur
   ohne echtes ESP-IDF geprüft. Die Natives eines Packages, die für die VM gebaut werden, sind eine eigene Phase (*natives of packages*, je Paket gezählt) und abbrechbar.

Nicht in dieser Phase: Edit-and-Continue, Auswerten beliebiger Ausdrücke.

## 9. Binäre Libraries und dynamisches Laden

Zwei Teile: **getrennte Übersetzung** (Code teilen, schneller bauen) und **dynamisches Laden** (Plugins, Treiber, Natives in einer VM in fire).

Stand: **Phasen A0, A, B, B2 und C umgesetzt** (C ohne Windows) ([Natives Backend (AOT): fire -> C](spec/NATIVE_BACKEND.md) "Klassen-Deskriptoren" und "Getrennte Übersetzung: `linkage`"): Klassen-Deskriptoren statt
`switch` in den Hooks der Runtime (A0); Module mit eigener Registrierung der Zahlen über Tabellen des Programms, in einer Datei hinter `FIRE_MODULES=1` (A);
`"linkage": "static"` (Projekt, `fire.native.json`, `--linkage`) mit Schnittstellendatei (Formatversion + ABI-Hash), Cache des Benutzers nach Inhalts-Hash,
`ember cache clean`, Varianten je Menge von Schaltern, öffentliche Schnittstelle einer Library als Wurzel (§11), Debug-Tabellen je Modul (ein Haltepunkt in einer
statischen Library hält); Desktop (gcc, clang, TinyCC, MinGW), wasm (Emscripten, `emar`) und ESP32 (die Module als eigene Übersetzungseinheiten der Komponente) (B);
jedes Modul bedient seine eigenen Klassen (Verteiler, Feld-Helfer, `is of`, Operatoren, Typargumente), fremde über Tabellen der Member in den
Klassen-Deskriptoren (der Rückfall der Runtime, auch die Basis für Plugins), private Member einer Library nur, wenn sie erreicht werden, Reflection-Zeilen und
Reflect.New je Modul, Natives in C, die für sich stehen, und die JSON-Engine in der Bibliothek ihres Moduls, Sections + `--gc-sections` (B2: der zweite Bau mit
`static` ist schneller als `source`, siehe Messwerte).
`"linkage": "shared"` (C, Linux und macOS mit gcc/clang): die Libraries als Shared Libraries neben dem Programm, das den Zustand der Runtime exportiert; jede
nennt ihre Schnittstelle, das Programm prüft sie beim Start (eine lesbare Meldung statt eines Absturzes). Windows (MinGW, unter Wine getestet): die Runtime eine DLL
für sich, die thread-lokalen Variablen hinter `fire_tl()`, was eine DLL vom Programm braucht über Zeiger, die ihre `fire_link_*`-Funktion beim Start füllt.
Plugins (Phase D b, [Natives Backend (AOT): fire -> C](spec/NATIVE_BACKEND.md) "Plugins"): `--linkage plugin` baut die Klassen eines Programms als Modul für sich (`.so`/`.dll` und `.fireplugin` für die
VM), ein Programm mit `"shared"` lädt es mit `Library.Load` (Prüfung nur über Hashes: die Schnittstellen der Module, die Konfiguration der Runtime), die Runtime
registriert seine Klassen (Deskriptoren, Typen von `catch` und Enums nach Namen, Reflection, statische Initialisierer) und seine Einheiten (nach Dimensionen, Faktor
und Symbol, neue Dimensionen auf freien Plätzen); Natives in C++ des Plugins in seiner Bibliothek (eine eigene Kopie; für die VM eine Bibliothek mit der C-ABI neben
dem Bytecode), Natives in C von Packages über die `fire_cn_` des Programms (es legt sie für alle an; fehlt eines, eine lesbare Meldung); JSON der Objekte der
Plugins (ihre Zeilen `JsonClassInfo`, die Runtime fragt sie nach Id und Namen); `class extends` von Klassen der Libraries und von Basistypen im Plugin (Methoden und
Properties mit Rümpfen, keine Felder; die Runtime hängt ihre Tabellen an die Klassen, die VM die Methoden); das Programm ist dann eine offene Welt;
Linux, Windows (MinGW, unter Wine) und die VM (sie lädt den Bytecode, Entscheidung 9.8). Debuggen eines Plugins (Debug-Build von Programm und Plugin): seine
Quellen bekommen beim Laden die nächsten Indizes (Ereignis `sources` des Debug-Protokolls, die VM schreibt die Zeilentabellen um), Haltepunkte nach Datei, Step Into, Scopes.
Tests: `FIRE_TESTS_ONLY=linkage`. Offen: `"shared"` mit msvc (Exporte der Modul-DLLs, Tabellen des Programms, die auf Daten von DLLs zeigen - nicht zu testen), in Plugins
Felder in `class extends` fremder Klassen (der Platz in den Objekten des Programms), benannte Argumente im nativen Programm auf ihren Objekten (die Namen und Vorgaben der Parameter in den Tabellen der Member),
**die Größe** (vorerst bewusst zurückgestellt: schneller bauen geht vor): mit `static` ist ein Programm noch
deutlich größer als mit `source` - CLI 2,7 MB statt 226 KB, `ui`-Beispiel 6,5 MB statt 2,3 MB, `print("hi")` 395 KB statt 26 KB (eine Library behält ihre
Schnittstelle, das Programm legt die Deskriptoren aller Klassen an, die irgendein Code einer Library anlegt - eine Erreichbarkeit über die Modulgrenzen fehlt).
**Umgesetzt:** die Erreichbarkeit der Klassen über die Modulgrenzen (`MadeBy` in der Schnittstelle, `ReachLibraryClasses`; `Reflect.New` mit Klassennamen als Text
erkannt): `print("hi")` 514 -> 441 KB, das minimale `ui`-Programm unverändert 9,9 MB (mit `source` 2,46 MB). **Offen:** die Erreichbarkeit der Methoden - die
Verteiler und Member-Tabellen einer Library zeigen auf alle Methoden ihrer Klassen; dafür müsste das Programm sie anlegen (Tabellen der Implementierungen je
Name, ein indirekter Aufruf im Verteiler der Library) und die Schnittstelle je Funktion sagen, was sie ruft. Wege:
die Erreichbarkeit beim Linken über die Modulgrenzen (die Schnittstellendateien sagen, was eine Library von einer anderen braucht; Tabellen und Deskriptoren nur
für Erreichtes), LTO als Option, ungenutzte Libraries-Teile mit `--gc-sections` (schon an) vollständig wegfallen lassen; Schalter wie Reflection und Probes gelten noch für alle Module (eine Variante je Menge); LTO; ein fertiges `.a`
aus dem Cache für ESP-IDF; ein Programm, das eine Klasse einer Library neu deklariert, wird mit `source` gebaut.

Getrennte Übersetzung (optional, Schalter `settings.linkage`: `"source"` = heute, Standard; `"static"`; `"shared"`):

* forge übersetzt jede Library/jedes Package zu einer eigenen Bibliothek (`.a`/`.lib` bzw. `.so`/`.dll`/`.dylib`) im Cache
  (`Packages/<name>/bin/<ziel>/<hash>/`); der Hash umfasst die Quellen, die Schnittstellen der Abhängigkeiten, Modus, Ziel und Compiler. Programme,
  die dieselbe Library benutzen (ember, forge, spark), teilen sich die gebaute Bibliothek. Das Package selbst bleibt Code-only.
* Die **Schnittstelle eines Moduls** (Klassen, Felder, Methoden, Signaturen, Einheiten, Enums) als Datei neben der Bibliothek; der Generator des
  Benutzers erzeugt gegen sie.
* Was heute "geschlossene Welt" ist, wird pro Modul: Klassen-IDs, Methoden-Verteiler, Ausnahme-Tabellen (`excMatches`), Reflection- und JSON-Tabellen,
  internierte Namen - Module **registrieren** sich beim Start in der Runtime, statt dass der Generator globale Konstanten vergibt. Devirtualisierung und
  Inlining nur innerhalb eines Moduls (oder mit `"static"` über eine Link-Zeit-Optimierung).
* Debug-Tabellen (Abschnitt 8) pro Modul.

Dynamisches Laden:

* **umgesetzt** (Phase D a; [Native code](language/18-native-code.md)): `Library.Load(path)` / `library.Get(name, signature)` - `dlopen`/`LoadLibrary` zur Laufzeit, Funktionszeiger als aufrufbare Lambdas (ergänzt `extern`,
  das nur feste Namen kennt). `Get(..., release: "free")`: die Freigabefunktion der Bibliothek - ein zurückgegebener Zeiger wird ein `NativeHandle`, das dem Besitz folgt
  (`delete` oder das Ende des Besitzers gibt ihn einmal frei), ein zurückgegebener String wird kopiert und gleich freigegeben. `NativeHandle` ist `[NoCopy]` (SPEC 5.12,
  vererbt): `flat`/`copy` verdoppeln es nie (eine `ArgumentException`, auch als Feld oder Element einer tiefen Kopie). Ebenso die Kopien der Threads
  (VM und nativ gleich, vor jedem Kopieren): `fire taking x`/`fire M(args)` (der Thread startet nicht), die Objekt-Argumente von `fire global` (nativ wurde
  der Auftrag vorher trotzdem eingereiht), `sync`/`sync flat` (Fall A, beim vollen `sync` auch Fall C; nichts wird zurückgeschrieben). Kein `taking` verschiebt
  ein Objekt; **umgesetzt**: `fire handover x` übergibt es ohne Kopie (alles Erreichbare, die Variable wird `undefined`, VM und nativ gleich, THREADING_DESIGN.md
  Abschnitt 1). `taking` kopiert alles Erreichbare, egal wem es gehört (auch ein Array-Literal in einem Feld; ein Array auch in der VM), beim `fire` im
  startenden Thread; Lambdas/Pointer darin sind eine `ArgumentException`. **Umgesetzt:** wann `fire global`-Aufträge (und Sektionen, Host-Callbacks)
  automatisch laufen, ist eine Build-Einstellung (`#globaljobs safepoints|sleep|sync`, `#nosync` = `sync`, Projekt `globalJobs`, fire.native.json, `--global-jobs`)
  mit EINER Liste sicherer Punkte für VM und nativ (Rücksprung einer Schleife, `Sleep`/Wartefunktionen, `sync globals`, Programmende; THREADING_DESIGN.md
  Abschnitt 7) - der Rückgabewert von `sync globals` ist in beiden gleich. **Umgesetzt:** andere Verweise auf übergebene Objekte (von vor dem `fire handover`, in jedem Thread) sind tot - jede Benutzung ist die
  `DestroyedException` "... was handed over to a thread ('fire handover')." (VM und nativ gleich, ohne neue Prüfung: die Teile bekommen eine neue
  Identität, nativ die nächste Slot-Generation; `==` vergleicht das Objekt; THREADING_DESIGN.md Abschnitt 1).
  **Umgesetzt:** die isolierte Kopie der Globals für einen Host-Callback, wenn das Hauptprogramm nicht mehr läuft (VM; nativ läuft dann keiner mehr),
  folgt den `[NoCopy]`-Regeln (vor jedem Kopieren abgelehnt, der Callback läuft nicht, der Host bekommt die `ArgumentException` als Text). `is of`/`!`/`throw` eines zerstörten Objekts
  sind in VM und nativ eine `DestroyedException` (nativ las `isof_*` vorher den freigegebenen Speicher).
* **umgesetzt** (Phase D b): fire-Module als Plugins (`--linkage plugin`, `Library.Load`): ein Programm mit `"shared"` (und die VM) lädt sie zur Laufzeit, registriert
  ihre Klassen; `Reflect.New("Kit.MyDriver")` findet sie; Prüfung der Schnittstelle beim Laden (Hash), eine verständliche Fehlermeldung statt eines Absturzes.
  spark lädt so die Treiber installierter Packages (der Treiber-Agent: das Prelude jedes Packages mit Treibern einmal als Plugin für die VM übersetzt und im Cache,
  `Library.Load` + `Reflect.New`; passt ein Plugin nicht, der alte Weg über `#import`; [Devices](devices/README.md), Test `FIRE_TESTS_ONLY=drivers`).

## 10. Clipboard, Drag & Drop

Stand: **umgesetzt** ([Grafik – Framebuffer, Zeichnen und Fenster](spec/GRAPHICS_LAYER.md) "Drag & Drop aus anderen Programmen, Zwischenablage", [User interfaces](ui/README.md) "Textfeld", "Mehrzeiliges Textfeld" und "Drag & Drop", [Natives Backend (AOT): fire -> C](spec/NATIVE_BACKEND.md) "Die eigene Anzeige"):
`Clipboard.GetText`/`SetText`/`HasText`, `GetImage`/`SetImage`/`HasImage` (PNG über `Framebuffer.ToPng`, unter Windows auch `CF_DIB`) und `GetFiles`/`SetFiles`/`HasFiles` (`text/uri-list`, unter
Windows `CF_HDROP`, nativ und in der VM) - VM und nativ über fire's eigene Anzeige, ohne Desktop eine eigene Zwischenablage des Programms, unter X11 auch mit dem, was vor dem Start kopiert wurde; die Ereignisse `DropFiles`/`DropText` mit Position
und `DragHover`/`DragLeave`, solange etwas aus einem anderen Programm über dem Fenster schwebt; im `ui` die Auswahl im Textfeld mit Kopieren/Ausschneiden/Einfügen, Doppelklick markiert ein Wort,
Dreifachklick alles bzw. die Zeile (`root.clickCount`), das mehrzeilige Textfeld `UI.TextArea`, Drag & Drop zwischen Elementen (`OnDragStart`, `AllowDrop`, `OnDragOver`, `OnDrop`, `OnDragLeave`,
`OnDragDone`, `UI.DropEffect`) mit einem Bild am Zeiger (`DragData.ShowImage`: `DragData.Image`, ein durchscheinender Schnappschuss des Quellelements oder ein Schild mit dem Text), Drops aus
anderen Programmen an das Element darunter und ihr Schweben (`UI.DragData.Pending`); Ziehen aus dem Fenster heraus in andere Programme (`Window.StartDrag`: Text und Dateien, die Antwort
Kopie/Verschieben) unter Windows (OLE: `IDataObject` mit `CF_UNICODETEXT`/`CF_HDROP`) und X11 (XDND), in der VM und nativ, unter Wayland (`wl_data_device.start_drag`) nativ - das `ui` übergibt ein Ziehen mit Text oder Dateien,
sobald der Zeiger das Fenster verlässt (`UI.DragData.AllowExternal`); wo die Plattform das nicht kann (`Window.CanStartDrag()`), bleibt das Ziehen im Fenster. Rückgängig/Wiederholen in `TextBox`
und `TextArea`, Ziehen der Markierung (verschieben, mit Ctrl kopieren, in andere Felder und Programme), Doppelklick in `ListBox`/`ListView`/`TreeView` über `root.clickCount` (`OnActivate`).

**Offen:**
- Ziehen aus dem Fenster heraus unter macOS (`NSDraggingSession`) und in der VM unter Wayland; dort bleibt ein Ziehen im `ui`
  im Fenster (`Window.CanStartDrag()` sagt `false`).
- Wayland-Ziehen nur mit weston (X11-Backend unter Xvfb) getestet, nicht mit GNOME/KDE.
- Das Bild am Zeiger gibt es nur im Fenster: draußen zeigt der Desktop sein eigenes Zeichen (ein Bild für OLE/XDND fehlt).
- Drag-out in der VM unter echtem Windows prüfen (OLE-Pfad nur unter Wine nativ getestet; die VM läuft unter Wine als `win-x64`-Build - die
  Zwischenablage mit `CF_HDROP` wird so geprüft -, ein Ziehen mit der "Hand" dort fehlt noch).

Ursprünglicher Plan:

* `Clipboard.GetText`/`SetText`, `GetImage`/`SetImage` (`graphics.Image`), `GetFiles`; im `ui`: Kopieren/Einfügen in `TextBox` und eigenen Elementen.
* Drag & Drop: Dateien aus dem Betriebssystem in ein Fenster (`windows`: Ereignis `Drop`), innerhalb des `ui` zwischen Elementen (`DragStart`,
  `DragOver`, `Drop` mit Daten und Effekt); Drag aus dem Programm heraus später (jetzt: Windows und X11).
* Nativ über die Anzeige der Plattform (Clipboard, Drop-Ereignisse), in der VM über die C#-Natives von `windows`/`ui`.

## 11. Ungenutzten Code weglassen

**Umgesetzt (Phasen A-C, Stand und Messung: [Natives Backend (AOT): fire -> C](spec/NATIVE_BACKEND.md) "Größe des Programms").** Anlass war, dass ein minimales Programm mit `#import "ui"` (ein Fenster, ein `UI.Root`,
ein `UI.Label`) 7,85 MB C ergab und `gcc -O2` dafür über zwei Minuten brauchte. Die Ursache: `ui` benutzt die Reflection (Stile, Trigger, Bindungen setzen Properties per Name), und ein
einziger Aufruf eines `__refl_*` erzeugte **jede** Klasse des Programms mit allen Konstruktoren und Methoden. Jetzt:

* **Reflection nach Stufen** (A): Mitglieder per Name halten die Felder und Property-Zugriffe der gemachten Klassen fest, `Reflect.Call` deren Instanzmethoden, `Reflect.New` die Konstruktoren
  der Klassen in den Tabellen; die Tabellen beschreiben die erreichten Klassen (gemacht, benutzt, Basisklassen, `[Keep]`).
* **JSON** (B): Schreiben zieht nichts nach, Lesen die deklarierten Typen mit Unterklassen und Feldtypen, ein Slot ohne Klasse alle. `[NotSerializable]` (vererbt) und `"serializable": false`
  im Package (`ui`) schließen Klassen aus: Schreiben oder Lesen einer solchen ist eine `ArgumentException`, in VM und nativ gleich.
* **Tabellen** (C): gleiche Zweige der Feldhelfer einmal, `fp_` nur bei genommener Adresse, Reflection- und Proben-Tabellen ohne die geerbten Mitglieder jeder Klasse, Namenslisten einmal.
* **`[Keep]`** vor Klassen und Mitgliedern (nicht vererbt; SPEC 5.12 erlaubt Attribute jetzt auch vor Klassen ausdrücklich).
* **Stufen des Weglassens** (`"stripping"` in `fire.native.json` und in den Einstellungen des Projekts, `--stripping` auf der Befehlszeile; Zahl oder Name; ersetzt `"trim"`,
  das als Alias bleibt: `"all"` = 0, `"reflection"` = 1, `"reached"` = 3, `--keep-all` = 0): **0** `none` (alles, wie die VM; seit 12/2026 strippt auch ein Debug-Build mit Stufe 3, `--keep-all` ist der volle Build), **1** `protected` (jede Klasse
  und jeder öffentliche Member; ein privater oder geschützter nur, wenn erreicht - die Regel einer vorgebauten Library), **2** `methods` (jede Klasse mit Konstruktoren, Feldern und
  Properties; eine Methode nur, wenn benutzt - mit ihrer Beschreibung in den Reflection-Tabellen), **3** `all` (der Standard: nur das Erreichte). In jeder Stufe bleiben
  **Namen, die das Programm als Literal an die Reflection gibt** (`Reflect.New("Dog")`, `Reflect.Call(o, "Bark")`, `Type.Named("X")`, `Reflect.Get(o, "f")` - jeder Text der
  Funktion, die die Reflection ruft), und ein Zugriff auf etwas Weggelassenes ist ein klarer Fehler: „Class 'X' was left out of the build (stripping 3). Add [Keep] to 'X' or use
  stripping <= 2.“ (ebenso für Member). Proben funktionieren in den Stufen 2 und 3 (sie halten die Felder und Properties der gemachten Klassen). Mit `"static"`/`"shared"`
  behält eine Library in jeder Stufe außer 0 ihre Schnittstelle (Stufe 1); das Programm lässt weg wie mit `"source"`.
* Statische Initialisierer aller Klassen laufen weiter (Semantik unverändert).

Ergebnis: das minimale `ui`-Programm hat jetzt 2,29 MB C statt 7,85 MB (-71 %), `gcc -O2` braucht 49 s statt 140 s (-65 %); Messung für `graphics`, `scene3d`, JSON und Reflection in NATIVE_BACKEND.md.

**VM und nativ:** Die VM behält alles. Im Standard (Stufe 3) unterscheiden sich nur Suchen mit einem Namen, der erst zur Laufzeit entsteht, nach einer Klasse, die das Programm
nie erreicht, oder einer Methode, die es nie benutzt (`Reflect.New(name)`, `Type.Named(name)`, `Reflect.Call(o, name)`; `Type.Names()` und `Type.Of(o).Methods()` listen, was da
ist; JSON-`"$type"` außerhalb der deklarierten Typen): nativ der klare Fehler, in der VM gefunden. `[Keep]` oder eine kleinere Stufe machen beides gleich; getestet in allen
vier Stufen gegen die VM ("Weglassen (stripping)" in der nativen Gruppe, mit `static` in `FIRE_TESTS_ONLY=linkage`).

**Offen:**

* **D - Rapid Type Analysis für den Verteiler** (eine Methode nur, wenn eine Aufrufstelle mit passendem statischen Typ sie erreicht): gemessen, nicht gebaut - im `ui`-Programm kennen 81 %
  der Aufrufstellen über den Verteiler die Klasse schon, der Filter spart höchstens 4 % des Funktionscodes.
* **E - Natives der Bridges in `#if`-Abschnitten** (`graphics`, `windows`, Zwischenablage, Drag & Drop, Bilder, Slicer): nicht gebaut; gcc verwirft nicht benutzte `static`-Funktionen schon,
  der Gewinn läge bei TinyCC und der Größe der Datei.
* **F - Weglassen in der VM** (kleinere Images, schnellerer Start, dann auch dieselben Klassen per Name wie nativ): offen.
* ~~Mit Abschnitt 9 abstimmen~~: eine Library, die als `"static"`/`"shared"` vorgebaut wird, behält ihre Schnittstelle (öffentliche und geschützte Member, Stufe 1) - umgesetzt
  mit B2 und den Stufen. Offen: eine Erreichbarkeit über die Modulgrenzen, damit auch eine vorgebaute Library weglässt, was das Programm nicht braucht (Abschnitt 9).
* Die Stufen 1 und 2 sind für ein `ui`-Programm fast so groß wie 0: jeder öffentliche Member bzw. jeder Konstruktor jeder Klasse des Packages zieht seinen Code nach.
* Die Erkennung der Literale ist grob (jeder Text der Funktion, die die Reflection ruft); ein Name, der über eine Variable einer anderen Funktion oder aus einer Datei
  kommt, braucht `[Keep]` oder eine kleinere Stufe.
* Was bleibt, ist beim `ui`-Programm echter Code (`UI.Root`: Ereignisse, Fokus, Popups, Ziehen und Ablegen); kleiner würde es nur durch weniger Code im Package oder ein `ui`, dessen
  Teile (Drag & Drop, Popups) erst beim Benutzen erreicht werden.
* **Zu prüfen:** das minimale `ui`-Programm (Fenster, Root, ein Label) ist mit der Arbeit von `http-server` (Stand des Merges in `master`) auf 4,06 MB C in
  Stufe 3 gewachsen (vorher unter 4 MB); der Test erlaubt vorerst bis 5 MB. Herausfinden, was gewachsen ist (z. B. `forge stats` vorher/nachher:
  Recording des Renderers, Hover/Kontextmenüs, Grafik), und ob es das minimale Programm wirklich braucht - dann die Grenze wieder senken.

## 12. Bau-Reihenfolge der Quellen von Paket-Natives

**Problem.** Die Quellen der Natives eines Pakets (`native.sources` im `.fireproj`, davor `native.platformSources`) werden für die VM-Bibliothek und den nativen Build
**in eine Datei** gelegt, genau in der Reihenfolge der Liste (`PackageStore.ReadNativeSources`). Ein `#include "x.h"` auf eine andere Quelle desselben Pakets wird dabei
entfernt (`StripLocalIncludes`: "in this file already") - er wirkt also nicht. Was ein Header benutzt, muss in der Liste **vor** ihm stehen; sonst fehlen Typen und
Funktionen, obwohl der Header sie selbst einbindet. Gemerkt wird das erst beim Bauen, und in der VM fiel die Grafik dann still auf C# zurück (inzwischen meldet sie es,
`GraphicsLibrary.WarnFallback`).

**Wie es aufgetreten ist (Teil 4, GPU-Backend von `graphics`).** `fire_gfx_gpu.h` bindet `fire_gfx_vk.h` (der erzeugte Ausschnitt der Vulkan-Header) und
`fire_gfx_shaders.h` (die SPIR-V-Shader) ein. In `packages/graphics/graphics.fireproj` stand `fire_gfx_gpu.h` zuerst in der Liste; der Bau scheiterte mit
`unknown type name 'VkBuffer'`. Getauscht: die beiden Header, die es braucht, stehen jetzt davor -

```
"native/fire_gfx_fx.h",
"native/fire_gfx_vk.h",        (vorher nach fire_gfx_gpu.h)
"native/fire_gfx_shaders.h",   (vorher nach fire_gfx_gpu.h)
"native/fire_gfx_gpu.h",
"native/fire_bridge_graphics.h"
```

Innerhalb einer Datei gilt ohnehin C: definiert vor benutzt (der GPU-Helfer `fire_gfxb_gpuShape` steht in `fire_bridge_graphics.h` vor den Natives, die ihn rufen).

**Was es braucht (zum Vereinheitlichen).**
* Eine **feste Bau-Reihenfolge**, die das Paket ausdrücklich angibt statt sie aus der Lage in der Liste zu folgern - z. B. ein Index je Quelle
  (`{ "file": "native/fire_gfx_vk.h", "order": 10 }`) oder Gruppen (`"headers"` vor `"sources"`), gleich für `sources` und `platformSources`.
* Alternativ (oder zusätzlich) die lokalen `#include`s **auflösen** statt sie zu streichen: eine Quelle wird an der Stelle ihres ersten `#include` eingesetzt (einmal je
  Datei); dann ergibt sich die Reihenfolge aus den Abhängigkeiten selbst, und eine falsche Liste ist kein Fehler mehr.
* Eine **Prüfung beim Packen** (`ember pack`, Paket-Tests): jede Quelle, die eine andere des Pakets einbindet, steht nach ihr - mit einer Meldung, die Datei und Zeile nennt.
* Dieselben Regeln für alle Wege, die Quellen einsammeln: die VM-Bibliotheken (`PackageLibrary`, auch `EnsureGraphics`), der native Build (`CppGenerator`) und Plugins.

**Zweiter Fall: dieselben Deklarationen in zwei Paketen.** `graphics` (GPU-Backend) und `scene3d` brauchen beide einen Ausschnitt der Vulkan-Header. Im nativen Build liegen die
Quellen beider Pakete in einer Datei - zwei verschiedene Ausschnitte derselben Enums kollidierten (`redeclaration of 'enum VkResult'`). Gelöst ist es vorerst so: **ein**
Generator (`packages/graphics/native/tools/make_gfx_vk.py`; der von scene3d ruft ihn nur auf) liest beide Backends und schreibt dieselbe Datei als
`graphics/native/fire_gfx_vk.h` und `scene3d/native/s3d_vk.h`, unter einem gemeinsamen Include-Guard (`FIRE_VK_DECLS_H`); beide Backends binden sie nur ein, wenn der Guard
noch nicht gesetzt ist. In der VM baut jedes Paket seine Bibliothek allein und hat seine vollständige Kopie. Sauberer wäre, wenn ein Paket Header eines Pakets, von dem es
abhängt, **einbinden** könnte (scene3d nimmt den von graphics) - das gehört zur festen Bau-Reihenfolge oben: die Quellen der Abhängigkeiten zuerst, jede einmal.


**Umgesetzt (Branch `native-c`).**
* **Feste Bau-Reihenfolge je Quelle**: ein Eintrag von `sources`/`platformSources` (Paket und `.fireproj`) ist ein Pfad oder `{ "file": "native/x.h", "order": 10 }`
  (`NativeSourceList`, `src/fire.Package.Manager/NativeSources.cs`; im Projekt gilt die Zahl für jede Datei eines Musters). Alle Quellen eines Baus - erst die Plattformquellen, dann die
  gemeinsamen - werden **stabil** nach `order` sortiert (ohne Angabe 0: einfache Einträge behalten ihre Lage wie bisher). Eine einzige Stelle (`PackageNativeExtensions.SourcesFor`, gelesen von
  `InstalledImport.ReadNativeSources`) bedient alle Wege: die VM-Bibliotheken (`PackageLibrary`, der Fingerabdruck in `StandardSources`; `EnsureGraphics` von `ui-platform` liest dieselbe Methode), den nativen Build
  (`CppGenerator`), Plugins und die Bibliotheksmodule (`static`/`shared`, `StaticLinkage`). `ember pack`/Pack Library schreiben die Zahlen ins `package.json` des Pakets.
* **Prüfung statt Auflösung**: eine Quelle, die eine spätere Quelle desselben Imports einbindet, ist ein Fehler mit Datei und Zeile -
  `native/a.h:3: #include "b.h" is a source of the same package that is built after it - give 'native/b.h' a smaller build order ("order") than 'native/a.h', or list it before.` -
  beim Bauen (`ReadNativeSources`: VM, nativ, Plugins) und beim Packen (`Fpk.Forge`, für jeden Schlüssel von `platformSources`). Die lokalen `#include`s werden bewusst **nicht**
  automatisch aufgelöst: die Reihenfolge steht ausdrücklich da und ist im Editor sichtbar. Keines der Pakete von `native-c` und `ui-platform` verletzt die Regel.
* Die VM-Bibliothek eines Projekts wird neu gebaut, wenn die Projektdatei neuer ist (`InstalledPackage.DescriptionFile`) - eine neue Reihenfolge ändert keine Quelle.
* **Editor**: das Werkzeugfenster *Properties* zeigt die Eigenschaften der im Projektmappen-Explorer gewählten Datei (`FilePropertiesHost` mit `IFilePropertiesProvider`); eine C/C++-Datei
  eines Projekts hat *Part of the native build*, *Build order*, *Platforms*, *Position* und *Listed as*, geändert wird die `.fireproj` (`ProjectNativeFiles`).
* Tests: `FIRE_TESTS_ONLY=projects` (Lesen/Schreiben, Sortierung, Meldung, Rundreise, eine C-Bibliothek mit voneinander abhängigen Headern in der VM und nativ, Packen, die Dateioptionen).
* **Umgesetzt:** Header eines Pakets, von dem man abhängt, einbinden: `"native": { "uses": [ "io" ] }` im Manifest - die Quellen der benutzten Pakete kommen zuerst, jede einmal ([Natives der Pakete](packages/natives.md)).

## 13. Kleine und alte Ziele

Ziel: fire auf Mikrocontrollern ab 32 KB RAM / 128 KB Flash (Cortex-M, ESP32, RISC-V, PIC32), auf DOS (Real Mode und DPMI), Win 3.x, Win9x und NT 3.51 bis XP,
und ohne Betriebssystem auf dem PC (BIOS, UEFI).
Grundlage ist die Analyse auf `native-c` (Größen gemessen mit arm-none-eabi-gcc und avr-gcc): ab 32 Bit sinnvoll, 8-Bit-PIC nie (Hardware-Stack, kein
Daten-Stack bei XC8), AVR nur mit einem eigenen kleinen Profil.

**Umgesetzt** (Branch `pointer-kinds`):

* Drei Zeigerarten (`K_PtrVar`, `K_PtrByte`, `K_PtrElem`) statt `K_Pointer` + `width`; das Byte ist frei.
* Typisierte Arrays (SPEC 8.4.2): `int`, `int[N]`, `float`, `float[N]`, `bool`, `char`, `byte` als Elementtyp - strikt (falscher Typ: `ArgumentException`,
  andere Einheit: `UnitMismatchException`), `undefined` erlaubt; nativ gepackt (eine C-Zahl pro Element, `undefined` als Merker, Bitmaske erst bei Bedarf).
* `int x[4]` legt das Array überall gleich an (Local, Global, Feld mit dem Objekt); `int x[]` bleibt `undefined`.
* `#intwidth 32` (SPEC 8.2.2; `-i`, `intWidth` in Projekt und Ziel, `#if int32`); Standard bleibt 64 Bit, auch auf dem ESP32. Ein Wert hat überall 16 Byte (auch `int[64]`, ohne Zeiger-Kästen);
  mit `#intwidth 32`/`#floatwidth 32` teilen sich zwei Felder `int`/`float`/`bool` einen Wert (schmale Felder, NATIVE_BACKEND.md).

**Reihenfolge des Rests** (nach dem Abschluss von Abschnitt 9 auf `native-c`):

1. ~~**Kompaktes Format ohne Grenze bei den Objekten.**~~ **Umgesetzt** (Branch `targets`; NATIVE_BACKEND "Breite von `int`"). Vorher: 16 Bit Slot, 12 Bit Generation (65535 lebende Objekte/Arrays/Puffer). Neu: ein Objekt, Array oder
   Puffer trägt Slot (32 Bit, Nutzlast) und Generation (28 Bit, Kopf); der Zeiger steht in der Slot-Tabelle (Zeiger und Generation nebeneinander: eine Ladung).
   Zeiger in Arrays und Puffer (`ref a[i]`, `p + n`) zeigen auf einen **Kasten** `{Adresse, Slot, Generation, Zähler}` (16 Byte pro lebendem Zeiger, nicht pro
   Array oder Element), gezählt wie Strings, wiederverwendet über eine Freiliste. Mit `#performance` (keine Tabelle) tragen alle direkt ihren Zeiger. Bleibt: 65535 Einheiten.
   Später, wenn eine Messung es zeigt: einen Kasten mit Zähler 1 bei `p + 1` weiterschieben statt einen neuen zu holen.
1b. **Köpfe der Werte getrennt und schmal speichern** (Vorschlag des Benutzers, nach Punkt 1). Ein Wert besteht aus Kopf (Art, Einheit bzw. Enum, Generation)
   und Nutzlast. Auf 64 Bit sind das heute 8 + 8 Byte, obwohl der Kopf mit 32 Bit (oder weniger) auskäme - die andere Hälfte ist Füllung für die Ausrichtung.
   * **Idee:** wo Werte im Speicher hintereinander stehen (Elemente eines Arrays ohne Elementtyp, Felder eines Objekts, Globals, `List`/`Dictionary`), stehen
     erst X Köpfe und dann X Nutzlasten, X so gewählt, dass die Gruppe auf die Ausrichtung aufgeht: 64 Bit mit 4-Byte-Köpfen in Zweiergruppen (8 + 16 Byte)
     = 12 statt 16 Byte pro Wert (-25 %), mit 2-Byte-Köpfen in Vierergruppen (8 + 32) = 10 Byte; das kompakte 32-Bit-Format mit 2-Byte-Köpfen = 6 statt 8 Byte.
     Die Breite des Kopfes richtet sich nach der Wortbreite (16-Bit-Ziele heute nach der Breite von `int`). Keine echte Kompression - nur die Füllung fällt weg.
   * **Voraussetzung:** die Generation wandert aus dem Kopf in die Nutzlast (Punkt 1: Slot und Generation der Objekte; auf x86-64/ARM64 hätten auch die
     oberen 16 Bit eines Zeigers Platz), dann bleiben im Kopf nur Art (4 Bit), ein paar Merker und Einheit/Enum (16 Bit).
   * **Gilt nur im Speicher:** ein Wert in einer C-Variablen, als Argument oder Rückgabe bleibt das `Value`-Struct (Register); Lesen/Schreiben eines Elements
     oder Feldes sind zwei Zugriffe, in der Gruppe meist in derselben Cache-Zeile.
   * **Zu klären:** Zeiger auf Elemente und Felder (`ref a[i]`, `K_PtrElem`) zeigen dann auf zwei Stellen (der Kasten aus Punkt 1 hilft); Natives, die heute
     `Value*` eines Arrays sehen (`arrItems`), brauchen Zugriffsfunktionen; der Debugger und JSON lesen über dieselben Funktionen; Messung vorher (ein `ui`-Programm,
     ein Programm mit vielen Objekten) - typisierte Arrays und Puffer sind schon ohne Köpfe gepackt, der Gewinn liegt bei Objekten und gemischten Arrays.
   * **Gemessen** (Branch `targets`, 218 native Testprogramme, 64 Bit, alle Allokationen gezählt): Heap 50,9 MB, davon Strings 25,7 MB, Felder der Objekte 4,6 MB,
     Elemente gemischter Arrays 8,0 MB (zusammen 25 %), **Köpfe der Objekte 9,6 MB** (108.759 Objekte zu je 88 Byte: `Owned` 32, `cls`/`nfields` 8, die eingebettete
     `OwnList` 40, `targs` 8). Die getrennten Köpfe sparten 6 % (12/16) bis 9 % (10/16) des Heaps, bei Programmen über 100 KB im Median 37 % Wertanteil, also 9-14 %.
     Ein schmalerer Objektkopf (die `OwnList` eines Objekts braucht nur `head`/`tail`; `mark`, `depth`, `parent` gehören den Scopes, `holder` ist das Objekt selbst;
     `targs` nur bei generischen Klassen) spart 32-40 Byte pro Objekt = 7-8 % des Heaps - bei viel kleinerem Umbau. Vorschlag: erst den Objektkopf, dann neu messen.
   * **Umgesetzt: schmaler Objektkopf** (Branch `targets`, Entscheidung des Benutzers: erst der Kopf, dann neu messen). Die Besitzliste eines Objekts entsteht erst,
     wenn es etwas besitzt (`objOwned`; `objOwns`/`objOwnedHead` lesen): der Kopf hat 56 statt 88 Byte. `moveReachable` legt die Liste erst an, wenn wirklich etwas
     umzieht. **Neu gemessen:** nur 3,6 % der Objekte bekommen eine Liste; die Köpfe der Objekte kosten 3,87 statt 5,93 MB - **7,9 % weniger Heap**. Die getrennten
     Köpfe brächten auf demselben Stand weitere 8,6 % (12/16) bis 12,9 % (10/16). **Entscheidung des Benutzers:** die getrennten Köpfe höchstens später.
1c. **Rohdaten ohne Einheit: `byte` und `word`** (Entscheidung des Benutzers). `byte` und `word` sind Datentypen für rohe Daten **ohne Einheit**; Einheiten
   bleiben bei `int`, `int[N]`, `float` und `float[N]` (dort ändert sich nichts). Ab hier unterscheiden sich die beiden Formate.
   * **Umgesetzt:** Byte-Argumente der Natives sicher - lesende Natives nehmen einen Puffer oder ein Array aus Zahlen 0..255 (auch ein typisiertes; kopiert, bis der
     aufrufende Scope endet), füllende verlangen einen Puffer, alles andere ist eine `ArgumentException` statt eines Absturzes (VM und nativ: `bufOf` prüfte die Art
     nicht) - `bytesArg`/`bufferArg` in fire_rt.h (docs/packages/natives.md), alle Bridges umgestellt. `byte x[] = [...]` und `byte x[n]` (auch Felder, statische
     Felder, Globals; mehrdimensional: die inneren) deklarieren einen **Puffer** (SPEC 8.4.2): ein zugewiesenes Array wird ein neuer Puffer (int auf 8 Bit
     gekürzt, `undefined` 0); ein Pufferelement ist nie `undefined`, ein Nicht-int dort ist eine `ArgumentException` (vorher ein Laufzeitfehler).
     Ein Objekt als Argument einer Native ist in der VM wie nativ eine `ArgumentException` (die Grenze der Paket-Bibliothek, PackageNativeBinding; der Text
     nennt die Native statt der Funktion des Preludes) - meist scheitert der Prelude-Code vorher (`data.length`).
     (Behoben: die Bibliothek eines Pakets für die VM wird jetzt auch neu gebaut, wenn sich nur die Runtime ändert - `PackageLibrary.NewestSource` zählt den Stand von fire.Native mit.)
   * **Umgesetzt: `byte` ohne Einheit** - eine Einheit an einem `byte` (ein Wert mit Einheit, `byte b : m`, Feld, Parameter, Array) ist `TC017` des Typprüfers (auch lax ein
     Fehler, docs/tools/errors.md); ein gespeicherter Wert verliert seine Einheit (auch `x!byte`), VM und nativ. In Packages, Beispielen und Vorlagen gab es keinen `byte` mit Einheit.
   * **Umgesetzt: `word`** = das Maschinenwort des **Ziels**, vorzeichenlos, ohne Einheit (SPEC 8.10a): eine eigene Art von Wert (`ValueKind.Word`/`K_Word`, die Bits
     oberhalb der Breite 0) - die int-Schnellwege bleiben unberührt, ein Wort nimmt immer den langsamen Weg der allgemeinen Operationen (Value.WordOp, fire_rt.h `wordOp`).
     `TargetProfile.WordWidth` (64 auf windows/linux/macos, 32 auf esp32/freertos/wasm), `wordWidth` (16/32/64) eines Ziels in fire.native.json, `#if word16|word32|word64`,
     `Word.Bits`, `FIRE_WORD_BITS`; die VM folgt dem Ziel des Baus (`Value.WordBits`, `forge run`: 64). Mit 64 Bit **echt vorzeichenlos** (Ausgabe, Vergleich, Division,
     Modulo, `>>`, nach float). Regel: ein Wort auf einer Seite macht eine Wort-Operation (das int als Wort, Ergebnis abgeschnitten), ein float eine float-Operation; `x!word`,
     `w!int` (dieselben Bits), `w!float`; `word w = i` wandelt, `int i = w` will `w!int` (TC001). Dezimal-Literale bis 2^64-1. `$"{w:X}"`, JSON, `is of word`,
     Dictionary-Schlüssel, die C-ABI der VM (`FIRE_WORD`).
   * **Umgesetzt: `word a[] = [...]`, `word a[n]`, `new word[n]`** sind Puffer aus Maschinenwörtern (`ByteBuffer.ElementSize`/`Buf.elem`, Byte-Reihenfolge der Maschine; die
     Größe in Bytes hängt vom Ziel ab, dokumentiert): Index, `length` in Wörtern, `foreach`, `copy`, `++`, JSON als Zahlen-Array; `bytesArg`/`bufferArg` lehnen einen
     Wortpuffer ab, `wordsArg` nimmt Wörter (ein Wortpuffer ohne Kopie, ein Array kopiert; C-ABI `FIRE_WORDS`). Ein Test-Paket prüft es in VM und nativ.
   * **Umgesetzt (zum Teil): schmal und schnell** - der Generator kennt Wörter und Puffer, die er selbst gemacht hat (`KindWord`, `KindBuf`): Wort-Arithmetik und
     -Vergleiche, die Speicherung in `byte`/`word`, Elemente und `length` bekannter Puffer und `& | # << >>` zweier ints stehen als C da. Prüfsummen-Schleife über einen
     Bytepuffer in einer Methode (2 x 200 x 1.000.000, gcc -O2): 4,45 s -> 0,41 s.
     Die Puffer-Methoden für Bytes (`ToString()`, `ToUnicode()`, `ToUnicodeChar()`) sehen bei einem Wortpuffer alle seine Bytes; `ToLittleEndian()`/`ToBigEndian()`
     geben einen Bytepuffer, jedes Wort in dieser Reihenfolge (VM und nativ gleich).
     Ein Wortpuffer der VM mit 16/32-Bit-Wörtern (ein Bau der VM für ein fremdes Ziel) geht an eine Paket-Bibliothek als Kopie in 64-Bit-Wörtern und kommt
     auf seine Breite gekürzt zurück.
     Überladung nach `word` (`f(int)`/`f(word)`/`f(float)`): ein Wort passt genau, ein int besser in `word` als in `float`, ein float nie (Typprüfer, VM, nativ).
     **Umgesetzt** (nachgeprüft am erzeugten C): `byte`/`word`-Locals sind C-Variablen (`FireWord` für ein Wort, `FireInt` für ein Byte - ein Register, kein
     16-Byte-Wert; ein eigener `uint8_t`-Typ brächte nichts), `defined word`-Parameter und -Rückgaben gehen als `FireWord` durch die C-Schnittstelle (ohne
     `defined` kann ein Wort undefined sein und bleibt ein Value), und ein Puffer als Parameter (`byte buf[]`) oder aus einem Feld ist dem Generator bekannt:
     der Zugriff steht am Platz (`bufOf(s)->data[i]`). Prüfsummen-Schleife über einen Parameter und über ein Feld, 2 x 200 x 10 000: etwa 20 Instruktionen
     je Durchlauf (callgrind).
     Offen:
     16 Bit über ein Ziel mit
     `wordWidth` 16 getestet (VM und nativ auf dem Rechner, kein echtes 16-Bit-Ziel); ein Wort an einen `int`-Parameter (auch der Methoden eines Preludes) will `w!int` (TC001, so gewollt).
     (Umgesetzt: ein Wort an `extern`-Funktionen und `Library.Get` geht als seine Bits, VM und nativ.)
   * PCM und andere vorzeichenbehaftete Daten bleiben bei `int[16]`-Arrays (gepackt, mit Einheit); kein weiterer Typ.
2. ~~**Inline-C**~~ **Umgesetzt** (Branch `targets`; SPEC 8.1.1a, docs/language/18-native-code.md) - eine Funktion mit C-Rumpf, der unverändert an den Compiler geht (auch Assembler im Dialekt des Compilers, `#if watcom` / `#if gcc`):

   ```fire
   inline c int Add(int a, int b) { return a + b; }
   inline c undefined Beep(int hz) { _asm { mov al, 0B6h
                                           out 43h, al } }
   ```

   Parameter und Ergebnis sind C-Typen (`int` -> `FireInt`, `float` -> `Real`, `byte[]` -> die Bytes, `any` -> `Value`); der Generator baut den Wrapper wie bei
   den Natives der Packages. In der VM ist ein Aufruf ein Fehler (oder eine Alternative mit `#if native`); der Editor hebt den Rumpf als C hervor.
2b. **Eigener Scheduler für Ziele ohne Threads** (Entscheidung des Benutzers, direkt nach Inline-C): fire-Threads auch dort, wo das System keine hat (DOS,
   BIOS, UEFI, Win16, kleine Boards ohne RTOS). Eine Plattformschicht `std/fire_sched.h` setzt die Schnittstelle der Threads (Mutex, Bedingungsvariable,
   Thread starten/warten, ein Zeiger je Thread) mit eigenen "grünen" Threads um; der Wechsel des Kontexts ist je Architektur eine kleine Datei (`ucontext` auf
   POSIX zum Testen am Rechner, 16- und 32-Bit-x86 für Watcom). Gewechselt wird nur an den Safepoints der Runtime (der GIL gibt ohnehin alle 4096 ab) und
   beim Warten (Mutex, Bedingung, `Sleep`, `join`); ein Timer-IRQ (DOS/BIOS: `INT 08h`/`1Ch`) setzt nur ein Flag, das den nächsten Safepoint früher abgeben lässt -
   im IRQ selbst wird nie gewechselt (DOS und die C-Bibliothek sind nicht reentrant). Läuft niemand, schläft die Plattform (`hlt`). Ein Mutex übergibt beim
   Freigeben an den ersten Wartenden (fair). Test: `posix` mit `FIRE_GREEN_THREADS` lässt die Thread-Fälle der Suite auf dem eigenen Scheduler laufen.
   **Umgesetzt** (Branch `targets`): `std/fire_sched.h`, `sched/fire_ctx_ucontext.h` (Test am Rechner: alle 52 Thread-Fälle der Suite mit `FIRE_GREEN_THREADS`
   wie die VM) und `sched/fire_ctx_x86_16.h` (dos16: `setjmp`/`longjmp` zwischen laufenden Aufgaben, ein paar Befehle Assembler für den Start auf einem neuen
   Stack, `INT 1Ch` setzt das Flag; übersetzt mit `-zu` und ohne Stackprüfung, 16 KB Stack je Thread). Alle 40 Thread-Fälle ohne Imports laufen in DOSBox-X wie
   die VM. Die Haken der Runtime: `FIRE_PLAT_YIELD` (ein Safepoint gibt an bereite Aufgaben ab) und `FIRE_PLAT_PREEMPTED`.
   **Offen:** der Wechsel für 32-Bit-x86 (dos32, bios32, win32-legacy ohne Threads), Win16 (kooperativ über die Nachrichtenschleife), Boards ohne RTOS (ARM).
3. **`dos16`** - DOS im Real Mode ab 8086: OpenWatcom `wcc`, Huge Model (keine 64-KB-Grenze für die Daten von Arrays und Puffern),
   keine fire-Threads, Grafik über BIOS/VGA/VESA, Package **`dos`** (`int86`, Ports `In`/`Out`, `Peek`/`Poke` auf `far`-Adressen, Interruptvektoren;
   paralleler und serieller Port als Geräte), optional Package **`xms`** (Blöcke anlegen, zwischen Block und Puffer kopieren).
   Dazu **`#intwidth 16`** (native Breite des 8086/286); `word` ist dort 16 Bit (Punkt 1c).
   **Begonnen** (Branch `targets`): Zielprofil `dos16` (TargetProfile.Pc.cs: `int`/`float` 32 Bit, `word` 16, keine Threads), Toolchain `watcom` (`owcc`,
   Treiber in `src/fire.Native/Toolchains/`), Plattformpaket `native/platform/dos16` (Uhr, Sleep, Ende, Umgebung über `std/fire_platform_dos.h` und
   `std/fire_env_dos.h`; alle anderen Teile `none`), der Dialekt des Compilers (`native/runtime/cc/fire_cc_watcom.h`). Der Generator schreibt C89-taugliche
   lokale Arrays (keine Compound-Literals, keine nicht-konstanten Initialisierer). Programme ohne Imports laufen in DOSBox-X wie in der VM (Test in der Suite;
   SKIP ohne Open Watcom/DOSBox-X; von 139 Testprogrammen ohne Imports alle außer Threads und `#performance`; die Arrays über 64 KB laufen inzwischen auch). Eigenheiten von Open Watcom
   im Dialekt (`fire_cc_watcom.h`): Rundung zur geraden Zahl (`nearbyint`, `printf("%.*f")`), NaN-Vergleiche der 8087-Emulation.
   **Dateien** (`io`, `filesystem`; `std/fire_fs_dos.h`, Entscheidung des Benutzers): Pfade wie gewohnt `X:\FOLDER\FILE.EXT` (auch `/`), 8.3 erwartet, lange Namen
   soweit das DOS darunter sie hat, Groß/Klein gleich; was DOS zurückgibt (volle Pfade, aktuelles Verzeichnis, Listen) ist groß. `FIRE_FS_DRIVES` schaltet die
   Pfadregeln mit Laufwerken für Windows und DOS. Die VM rechnet weiter mit den Pfaden des Rechners. Test in DOSBox-X mit fester erwarteter Ausgabe.
   (Nebenbei: `__declspec(aborts)` erzeugte bei Open Watcom falschen Code - eine ungefangene Ausnahme hing; der Dialekt setzt kein `FIRE_NORETURN` mehr.)
   **Große Daten** (Arrays und Puffer über 64 KB): das Huge Model (`-mcmodel=h`, jeder Zeiger rechnet über Segmentgrenzen), Blöcke über 64 KB von `halloc`
   (`dataAlloc`/`dataFree` der Runtime, `FIRE_CC_BIG_ALLOC`), Löschen und Kopieren in Stücken bis zum Segmentende (`FIRE_CC_ZERO`/`FIRE_CC_COPY` - `memset`/`memcpy`
   der C-Bibliothek rechnen nur mit dem Offset), ebenso `fread`/`fwrite` der io-Brücke (`FIRE_CC_IO_STEP`); Größen in 32 Bit statt `size_t`. Gebunden wird
   gegen die C-Bibliothek des Large Model: deren Code liegt in einem Segment `_TEXT` (höchstens 64 KB), die des Huge Model ist rund 30 % größer und passt
   nicht mehr; Aufrufkonvention und Daten sind gleich, die Runtime gibt ihr keinen Block über ein Segmentende. Ein `int` im gepackten Array ist mit
   `#intwidth 32` 4 Byte (nicht 8). `ReadAll` einer Datei liest den Rest auf einmal in einen Puffer seiner Größe. Test in DOSBox-X (100000 Bytes, `int[30000]`,
   `any[9000]`, Kopien, eine Datei mit 100000 Bytes). Grenze: der freie DOS-Speicher (rund 400 KB neben dem Programm).
   **Konsole und Tastatur:** neues Standardpaket **`console`** ([The text console](stdlib/console.md)) für alle Ziele: `Console.Write`/`WriteAt` in den 16 Farben des
   Textmodus (`ConsoleColor`), `Clear`, Cursor, `Width`/`Height`, einzelne Tasten (`ReadKey`, `KeyAvailable`, `ConsoleKey`: Zeichen, Pfeile, Pos1/Ende, Bild,
   Einfg/Entf, F1-F12, mit Shift/Strg/Alt). Ein neuer Teil der Plattformschicht (`fire_console.h`, Schnittstelle `std/fire_console_c.h`): DOS über das BIOS
   (INT 10h/16h, Codepage 437), POSIX-Terminals (ANSI, termios), Windows (Konsolen-API; übersetzt mit den NT-Headern von Open Watcom, noch nicht ausgeführt),
   sonst `none`. Ohne Konsole (umgeleitet, die VM) einfacher Text und die Zeichen der Standardeingabe - das Programm verhält sich gleich. Tests: VM und nativ
   umgeleitet, ein Pseudo-Terminal (`script`), DOS in DOSBox-X (Bildschirm aus dem Videospeicher gelesen, Tasten über den Tastaturpuffer des BIOS).
   **`machine`** (Hardware-Paket, siehe unten; [The hardware of the PC](stdlib/machine.md)): Ports 8/16/32 Bit, physischer Speicher, CPU-Stufe und CPUID,
   CLI/STI, IRQ 0..15 (gezählt, verkettet oder selbst quittiert; fire-Code läuft nie im Interrupt - `Irq.Wait` in einem fire-Thread), CMOS-Uhr, Lautsprecher, PCI;
   ein neuer Teil der Plattformschicht (`fire_machine.h`: `std/fire_machine_x86_16.h`, sonst `none` - dort eine `MachineException`). Test in DOSBox-X.
   **Grafik** (Entscheidung des Benutzers: die `graphics`-Bibliothek läuft auch unter DOS): die Bibliothek rechnet mit eigenen Typen - `fire_gfx_int` (mindestens
   32 Bit: auf dos16 `int32_t`, sonst `int`), `fire_gfx_size` (Pixel und Bytes; auf dos16 `uint32_t`, sonst `size_t`) und `fire_gfx_malloc/calloc/realloc/free/
   copy/set/move` (`fire_gfx_mem.h`: auf dos16 die Blöcke der Runtime, sonst die C-Bibliothek - auf den anderen Zielen ändert sich nichts). Dazu die Stellen, die
   im 16-Bit-`int` überliefen (Clip-Grenzen `0x7FFFFFFF`, `byte << 8` in den Bildformaten, Konstantenprodukte, `(unsigned)`-Grenzprüfungen). Blöcke ab 16 KB kommen
   unter Watcom/Huge direkt von DOS (`FIRE_CC_BIG_FROM`: ein Puffer von 64000 Bytes kostete im Heap der C-Bibliothek 118 KB), der PNG-Kodierer nimmt dort
   kleinere Tabellen (32 statt 256 KB). Das Plattformpaket setzt `FIRE_GFX_NO_GPU`. Vergleich mit gcc bei denselben Breiten (Prüfsummen der Pixel): Linien,
   Kreise, Ellipsen, Polygone, Füllen, Text, Blits (auch gespiegelt/skaliert), `Resize`, Schatten/Unschärfe, PNG hin und zurück, Masken - gleich.
   Grenze: ein Programm mit der Grafikbibliothek hat rund 450 KB Code (je ~115 KB Grafik-C und übersetztes Prelude), daneben bleiben ~150 KB Daten
   (ein Palettenpuffer 320x200 und kleinere; ein RGBA-Puffer 320x200 nicht). Mehr Platz erst mit Overlays oder dos32.
   **Anzeige** (`windows` auf dos16, `std/fire_display_dos.h`): ein Fenster ist der ganze Bildschirm - Mode 13h (320x200, 256 Farben) bis 320x200, VESA 101h
   (640x480, 256 Farben, Bänke) darüber, wenn das BIOS ihn hat; der Framebuffer wird gestreckt. Ein Paletten-Framebuffer geht direkt in den Videospeicher und seine
   Palette in die DAC-Register (`FIRE_DISPLAY_PRESENT_FB`: die Brücke reicht den Framebuffer, keine Kopie als RGBA - 320x200 wären 256 KB), ein RGBA-Framebuffer
   über den 6x6x6-Farbwürfel und 40 Graustufen. Tasten vom BIOS (Set-1-Scancodes wie unter Windows: `fire_key_fromWin32`; gedrückt und losgelassen im selben
   Takt), die Maus über INT 33h (ihr Zeiger ist beim Schreiben eines Bildes aus); am Ende der Textmodus. Kein Fenster-Thread (`FIRE_WINDOW_NO_THREADS`). Keycodes
   und Modifikatoren der Display-Schicht sind `int32_t` (ein Keycode ohne Zeichen hat Bit 30). Tests in DOSBox-X (Videospeicher, DAC, VESA-Modus, Tasten).
   **Offen:** Mode 12h (640x480, 16 Farben, Bitebenen) und die CGA/EGA-Modi, ein `PackedFramebuffer` (1/2/4 Bit), nur geänderte Bereiche schreiben, die UI.
   **`dos`** und **`xms`** ([DOS and XMS](stdlib/dos.md)): Interrupts mit den Registern des 8086 (`Dos.Interrupt`, `DosRegisters`), DOS-Speicher, Vektoren,
   die Adresse eines Puffers als Segment:Offset; Blöcke im Speicher über 1 MB über den XMS-Treiber (`XmsBlock`, Kopien beliebiger Länge, am Ende freigegeben).
   Ein Teil der Plattformschicht `fire_dos.h` (`std/fire_dos_real.h`; dos32 später über DPMI). Test in DOSBox-X.
   **Geräte:** `devices` auf dos16 - `COM1`..`COM4` (UART direkt, 115200 8N1, FIFO; Empfang über den IRQ in einen Ringpuffer, Vektor und Maske am Ende zurück)
   und `LPT1`..`LPT3` (nur Ausgabe, BUSY/STROBE) als serielle Geräte (`std/fire_dev_dos.h`). Test in DOSBox-X (Dateien für COM1/LPT1, Empfang über den
   Loopback des UART).
   **`#intwidth 16`** (SPEC 8.2.2): jedes int und jede int-Konstante auf 16 Bit geschnitten - die VM (`Value.Ints16`), nativ beim Erzeugen (`FIRE_INT16`,
   gespeichert in 32 Bit, demselben Feld wie ein `char`), Direktive, `-i 16`, Projekteinstellung, `#if int16`, Editor. Tests: VM == gcc, und in DOSBox-X.
   **Offen:** weitere Grafikmodi (s.o.).
3b. **Die Natives eines Packages gehören in das Package** (Entscheidung des Benutzers, nach der Grafik auf DOS): der C-Code der Natives - auch die
   plattformabhängigen Teile, die heute in `native/platform/<platform>/` und `native/platform/std/` liegen (`fire_console_*`, `fire_machine_*`, `fire_dos_*`,
   `fire_dev_*`, `fire_fs_*`, ...) - liegt im Package und wird mit dem Package aktualisiert (ein neues Package bringt seine Umsetzungen je Plattform mit, ohne
   neue Runtime). Die Auswahl je Plattform über die Quellen des Packages (`ReadNativeSources` mit den Schlüsseln der Plattform und des Ziels); in der Runtime
   bleibt nur, was sie selbst braucht (Uhr, Threads, Speicher, der Kern der Plattform).
   **Stufe 1 umgesetzt:** `console`, `machine`, `dos`, `xms` bringen ihre Plattformteile selbst (`packages/<name>/native/fire_<name>_<plattform>.h`, gewählt über
   `platformSources`); zwei neue Schlüssel: `default` (eine Plattform ohne eigenen Eintrag) und `vm` (die Bibliothek der VM bekommt nur diese Schicht - dort
   "none"). Die gemeinsame Codepage-437-Tabelle bleibt als Hilfe der Plattformschicht (`std/fire_cp437.h`, auch für die DOS-Anzeige). Ein `#include "x.h"` mit
   Kommentar dahinter gilt jetzt auch als Include einer Quelle des Packages (er blieb sonst stehen). Test: die Regeln von `SourcesFor` (Projekt-Tests).
   **Stufe 2 (Entscheidung: Referenzen):** ein Teil, den mehrere Packages brauchen, gehört dem Package, dessen Kern er ist; ein anderes nimmt ihn über
   `"native": { "uses": [ "io" ] }` mit (dessen `platformSources` für das Ziel kommen vor die eigenen; das benutzte Package muss installiert sein).
   Umgesetzt: `fs` -> io (`packages/io/native/fire_fs_{c,posix,win32,dos,board,none}.h`; die Boards: `fire_fs_board.h` mit posix oder - `FIRE_NO_FS` - none),
   graphics benutzt io; `audio` -> audio (circuits benutzt es nur auf posix, windows und in der VM: ein Eintrag von `uses` kann seine Plattformen nennen,
   `{ "import": "audio", "platforms": [ ... ] }`), `net`, `tls` (benutzt net), `dev` -> devices, `gpio`, `i2c`, `spi`, `usb`, `wifi`.
   **Stufe 3:** `display` -> windows; `native.headers`: die Dateien, die eine Quelle einbindet, ohne selbst Quelle des Builds zu sein, liegen in jedem Build als
   Dateien neben dem Programm (`pkg/<import>/`, NativeRuntimeFiles schreibt sie wie die Runtime), das `#include` nennt sie dort (auch in `#if`; zuerst eingesetzt -
   das machte das C eines minimalen ui-Programms 5,1 statt 2,8 MB groß, alle Anzeigen standen darin). Damit bleiben alle Teile so geschrieben wie vorher in `native/platform/std` - je Plattform eine Datei (die
   Auswahl, z. B. `fire_audio_desktop.h`, `fire_display_select.h`, oder gleich die Umsetzung), die übrigen sind Header; die Umbauten von Stufe 2
   (`FIRE_<TEIL>_USE_<X>`, Wächter in jeder Datei) sind zurückgenommen. `FIRE_PLATFORM_<TEIL>_C_HEADER` gibt es nicht mehr; in `native/platform` bleibt nur, was
   die Runtime selbst braucht (`fire_platform.h`, Scheduler, Umgebung) und `fire_cp437.h` (Konsole und DOS-Anzeige).
3c. **Package `x86`** (umgesetzt, Wunsch des Benutzers): ein dos16-Programm wechselt in den 32-Bit-Protected-Mode oder den 64-Bit-Long-Mode, führt dort eine
   Routine (Maschinencode als `byte[]`, Register hin und zurück) aus und kommt zurück; Speicher über 1 MB (`ReadLinear`/`WriteLinear`/`Move`), A20, Erkennung
   von V86 (EMM386/Windows: ohne VCPI/DPMI kein Wechsel) und 386/Long Mode (docs/stdlib/x86.md). Zwei kleine Stubs (NASM, als Bytes in `fire_x86_stubs.h`).
   Getestet: Protected Mode aus fire in DOSBox-X; beide Stubs unter QEMU ohne DOS (Bootsektor). Offen: Long Mode aus fire unter DOS auf einem 64-Bit-Rechner
   (QEMU mit FreeDOS - der Download ist in dieser Umgebung gesperrt), und **fire-Code im Protected Mode** - eine Funktion, für das 32-Bit-Ziel übersetzt
   (kommt mit `dos32`/`bios16`/`bios32`: dieselbe Runtime mit flachem Speicher), als Routine mitgegeben.
4. **`dos32`** - DOS mit DOS-Extender ab 386 (**umgesetzt**): Open Watcom 386, der Extender DOS/32A steckt im Programm (`-bdos32a`: eine .exe, kein
   DOS4GW.EXE daneben), flacher Speicher, `int`/`float` 64 Bit wie auf dem Desktop (dieselben Ergebnisse wie die VM), fire-Threads über den eigenen Scheduler
   (`std/sched/fire_ctx_x86_32.h`, Takt über IRQ 0). Die Packages mit Real-Mode-Code dienen dos16 und dos32 mit denselben Dateien über
   `platform/std/fire_dos_bios.h` (BIOS über `int386` - der Extender reicht Interrupts nur mit Registern hinunter -, das erste Megabyte an seiner linearen
   Adresse, DPMI 0300h für einen Interrupt mit Puffer, z. B. die VESA-Information): Konsole, Anzeige von windows (Mode 13h, VESA 101h), serielle Ports;
   machine hat `fire_machine_x86_32.h` (CPUID, 32-Bit-Ports, physischer Speicher über 1 MB per DPMI 0800h, IRQs gemeinsam mit dos16), dos hat
   `fire_dos_dpmi.h` (Interrupts im Real Mode über DPMI; ein Puffer des Programms liegt über 1 MB: DosException). xms und x86 gibt es dort nicht (der Speicher
   gehört dem Programm, es ist schon im Protected Mode). Getestet in DOSBox-X mit denselben Programmen wie dos16.
   Offen: ein Package **`dpmi`** (Interrupts mit Registersatz, Real-Mode-Aufrufe, Selektoren, DOS-Speicher als Puffer des Programms).
5. **`bios16` und `bios32`** - ohne Betriebssystem, vom BIOS gestartet (Entscheidung des Benutzers: `bios16`/`bios32` geteilt; zuerst die BIOS-Ziele, danach die Grafik):
   * **`bios16`**: Real Mode ab 8086, die Breiten und das Huge Model von dos16 (Open Watcom `wcc`); BIOS-Dienste direkt (`int 10h`, `13h`, `16h`, `1Ah`).
   * **`bios32`**: 32-Bit-Protected-Mode mit flachem Speicher ab 386 (Open Watcom `wcc386`), die Breiten von dos32; das Boot-Image schaltet selbst in den
     Protected Mode, BIOS-Dienste über einen kurzen Rücksprung in den Real Mode.
   * Start über ein eigenes Boot-Image (Bootsektor lädt das Programm von Diskette/Platte, in QEMU als `-drive`/`-fda`); Ende in QEMU über den Debug-Port.
   * **Zwei Stufen, wählbar** (Entscheidung des Benutzers): **minimale libc** (Grundlage; eigener Startcode, Heap aus der Speicherkarte - `int 12h`/E820 -,
     Strings, `snprintf` mit Gleitkomma, Mathe, `setjmp`; Ausgabe auf Bildschirm und seriellen Port, Tastatur, Zeit über das BIOS; keine Dateien) oder darauf
     aufbauend ein **Mini-DOS** (ein `int 21h`-Dienst über dieser libc: Speicher, Ausgabe, Tastatur, Zeit, Vektoren, Ende, Dateien nur lesend aus dem Boot-Image),
     mit dem die Packages laufen, die DOS aufrufen (`dos`, `xms`, ...). Auswahl über das Ziel bzw. eine Option des Ziels.
   * Kein Audio, kein Netz; fire-Threads über den eigenen Scheduler (Takt über IRQ 0) wie dos16/dos32. Nur Grafik, grober IO (Bildschirm/Konsole, Tastatur,
     serieller Port) und die Hardware-Packages.
   * Tests in QEMU (`qemu-system-i386`) ohne Fenster: Ausgabe über den seriellen Port, Ende über den Debug-Port.
   * **Stand `bios16`** (umgesetzt, beide Stufen): das Boot-Image `<programm>.img` ist eine FAT12-Diskette von 1,44 MB (`Fat12Image`): der Bootsektor mit BPB lädt
     `FIRE.EXE` (die erste Datei, am Stück), dazu kommen die Dateien und Ordner des Ordners `disk` neben dem Programm (8.3-Namen); `fsck.fat` und mtools lesen sie.
     Eigener Start (`fire_bios16_start.asm`), Heap bis zur Grenze aus `int 12h`, ein `int 21h` der Plattform für die C-Bibliothek von Watcom (Konsole auf
     Bildschirm und COM1, Tastatur, Zeit), fire-Threads über den eigenen Scheduler (Takt über `INT 1Ch`).
     **`bios16`** = die minimale libc; **`bios16-dos`** = dazu das Mini-DOS (`fire_bios16_dos.h`): Dateien nur lesend von der Diskette (öffnen, lesen, suchen,
     Muster, Ordner, aktueller Ordner, Zeit und Attribute; Schreiben wird mit „Zugriff verweigert“ abgelehnt) und der Speicher von DOS (48h/49h/4Ah) - damit
     laufen `io`, `filesystem` und `dos` wie auf dos16. Getestet in QEMU (`FIRE_TESTS_ONLY=bios16`).
     Gebunden mit `option nofarcalls`: QEMU 8.2 rechnet einen Near-Call, der unter IP 0 umläuft, nicht in 16 Bit (die Umwandlung der Far-Calls durch wlink
     erzeugt solche). Offen: `xms` (das Mini-DOS hat keinen XMS-Treiber), `bios32`, die Grafik.
6. **`efi-x64`** - eine UEFI-Anwendung (PE32+; clang + lld-link oder mingw-w64 x86_64 ohne CRT), bleibt in den Boot Services: Konsole über ConIn/ConOut, Grafik über
   den GOP-Framebuffer, Zeit und `Sleep` über Timer-Ereignisse, Speicher über `AllocatePool`. Keine fire-Threads; Audio, Dateien und Netz wie bei `bios16`/`bios32` nicht.
   EFI mit 32 Bit nicht (solche Rechner haben praktisch immer ein CSM: dort laufen `bios16`/`bios32`).

   Gemeinsam für `bios16`, `bios32` und `efi-x64`: eine kleine freistehende C-Bibliothek für die Runtime (Heap aus der Speicherkarte - E820 bzw. die der Firmware -,
   `snprintf`, Strings, Mathe, `setjmp`).
7. **`win16`** - Windows 3.x (**umgesetzt**, Grundstock): Open Watcom `wcc -bwindows`, das Huge Model wie dos16 (Arrays über 64 KB), die Breiten von dos16,
   fire-Threads als Aufgaben des eigenen Schedulers (`std/sched/fire_ctx_win16.h`: ein Stack-Segment je Aufgabe über `GlobalAlloc` mit dem Stack-Kopf von
   Windows, `-zu`, Fensterprozeduren mit `__loadds`, Zeitscheiben über `GetTickCount`; sie laufen, solange das Programm an der Reihe ist). `std/fire_platform_win16.h`: das Programm beginnt in `WinMain` (Argumente aus der Befehlszeile, dann der erzeugte Einstieg
   `fire_win16_main`), Uhr über `GetTickCount`, Schlafen hält die Nachrichten am Laufen (kooperatives Multitasking), die Ausgabe geht in die Datei aus
   `FIRE_STDOUT` oder wird am Ende in einem Fenster gezeigt. Das Paket `windows` hat `fire_display_win16.h`: ein eigenes Fenster über GDI (`StretchDIBits` in
   Bändern unter 64 KB, Palette als 8-Bit-DIB, RGBA als 24-Bit), Tasten aus `WM_KEYDOWN` (Scancode wie unter Win32), Text aus `WM_CHAR`, Maus, Größe, Schließen.
   Getestet unter Wine (sein 32-Bit-Teil führt 16-Bit-Programme aus) in Xvfb: dieselbe Ausgabe wie die VM, große Arrays, ein Fenster (Pixel mit `GetPixel`
   zurückgelesen, Tasten). Offen: die Zwischenablage von Windows, Ausgabe live in einem Fenster statt am Ende, Dateidialoge.
   **scene3d auf 16 Bit** (win16, dos16): die Engine zählt ihre Puffer mit `s3d_size` (32 Bit unter Watcom/16 Bit, sonst `size_t`) und holt sie über die Blöcke
   der Runtime (`S3D_MALLOC`/`S3D_FREE`/`S3D_COPY`/`S3D_ZERO` -> `dataAlloc`/`dataFree`/`dataCopy`/`dataZero`; außerhalb von fire die C-Bibliothek); `realloc`
   gibt es dafür nicht mehr (`s3d_grow` holt einen neuen Block und kopiert). Ein Tiefenpuffer, eine Schattenkarte oder eine Textur darf damit über 64 KB groß
   sein. Auf win16 läuft das Beispiel `Scene3D` (640x480); getestet mit 160x120 unter Wine (dieselben Zahlen wie die VM; einzelne Farben weichen um 1 ab - der
   x87 rundet anders als SSE). Auf dos16 reicht der konventionelle Speicher neben dem Programm (~500 KB mit scene3d) nur für kleine Bilder (getestet 64x48;
   Framebuffer, Tiefenpuffer und die Pixel der Kamera nehmen je 4 Byte pro Pixel). dos16 übersetzt dafür wie win16 mit `-zt=16` (DGROUP war mit scene3d zu
   voll). Dabei gefunden: `dataFree(NULL)` gab unter Watcom/Huge `hfree(0)` an DOS weiter (ein freier Platz der Tabelle großer Blöcke ist auch NULL).
8. **`win32-legacy`** - Win9x, NT 3.51 bis XP (OpenWatcom `wcc386`): Synchronisation ohne Vista-APIs (Critical Section und Events statt `SRWLOCK`/
   `CONDITION_VARIABLE`), `GetTickCount` statt `GetTickCount64`, ANSI/Unicode-Schicht für 9x, `inet_addr` statt `inet_pton` (NT 3.51: Winsock 1.1), TLS über
   mbedTLS statt Schannel, kein USB, GDI aus dem laufenden Umbau.
9. **Ebene 2 im Generator**: typisierte Locals und Parameter als C-Typen (`int8_t`, ...) - in `#strict` überall, sonst wo der Generator den Typ beweist; Felder
   gepackt pro Klasse später.
   **Begonnen:** Stufe 1 (typisierte Arrays im Generator, `KindArr`, auch Felder), Stufe 2a (Merkmal „schmal“, skalare Plätze und Variablen für Ints der
   Programmbreite, floats, Zahlen mit Einheit, bools aus Vergleichen und `word`; docs/spec/NATIVE_BACKEND.md "Skalare"), Stufe 2b (Parameter und Rückgaben
   als C-Typen: über `defined int`/`float`/`word`/`bool` und `trust` - SPEC 8.10b, der Typprüfer warnt mit TC022 -, ein C-Rumpf je Methode und die
   Value-Funktion davor; NATIVE_BACKEND.md "Parameter und Rückgaben als C-Typen"). Felder als C-Typen (`defined`-Felder direkt als Zahl gelesen und geschrieben, NATIVE_BACKEND.md). Gepackte Objekte (`defined`-Felder als
   C-Zahlen hinter den Slots). Der Objektkopf ist kleiner (Besitzliste und Typargumente in einem Block, der erst bei Bedarf entsteht). Gepackte Objekte auch mit JSON,
   Reflection, Threads und im Debugger (über die Plätze der Felder, `FirePlace`). Auch über Module und Plugins hinweg (in Modulen entscheidet die Deklaration), mit Adressen
   (`K_PtrField`: ein Zeiger auf ein `defined`-Feld, Schreiben wird wie eine Zuweisung geprüft - auch in der VM).
   **Messung (Frage des Benutzers: woher die 350 KB eines Grafikprogramms auf dos16 kommen).** Grafik-C ~85 KB (~23 Byte je Zeile, normal), Runtime 75 KB,
   C-Bibliothek 46 KB - und **109 KB aus fire übersetzter Code** für 725 Zeilen (Prelude der Grafik + Programm), ~150 Byte je Zeile: `DrawRoundRect` (4 Zeilen,
   reicht an ein Native weiter) wird 298 Zeilen C und 4,7 KB. gcc `-m32 -Os` erzeugt aus demselben C ebenso viel (108 KB) - es ist der allgemeine Code, nicht
   der 16-Bit-Modus. Wo er steckt (Versuch: jeweils eine Gruppe weggelassen, im DOS-Build): Tests auf eine laufende Ausnahme nach jedem Schritt ~11 KB,
   Gültigkeitslisten (`leave`/`adopt`/`transferTree`) ~8 KB, Prüfungen der Parameter ~8 KB, `retain`/`release` ~4 KB; der Rest (~70 KB) sind die 8-Byte-`Value`s
   selbst (Kopien, Aufrufe mit Values, Feldzugriffe) - das nimmt erst diese Ebene 2. Schon umgesetzt: kein `retain`/`release` für Parameter, die nach ihrer
   Prüfung `int`/`float`/`bool` sind (DOS 109 -> 103 KB, gcc 108 -> 79 KB), der Zustand des Threads im Datensegment unter Watcom/Huge (`FIRE_CC_NEAR_DATA`).
   Methoden mit erklärtem skalaren Rückgabetyp ohne `adopt`: mit `defined` (die VM erzwingt ihn, der Generator gibt die C-Zahl zurück).
   **Messung (Punkt 2 der Arbeitsreihenfolge):** ein Programm mit Klassen, Feldern und Rechnen: mit `defined` an Feldern und Parametern ~30 % weniger Laufzeit
   und ~23 % weniger fire-Code; direkte Aufrufe statt der Verteiler allein (Typ-Hinweise des Typprüfers an den Generator) brachten nichts - verworfen.
   **Entscheidung des Benutzers: herleiten, die Sprache bleibt** - und die Pakete erklären, was kein `undefined` annimmt, selbst mit `defined`
   (am Aufruf geprüft, der C-Rumpf rechnet mit C-Zahlen). Wo ein Wert wirklich `undefined` sein kann, testet der Paketcode ihn ausdrücklich (Vorgabe
   oder Abbruch) und übergibt ihn mit `trust`. **Umgestellt:** scene3d (mit physics, effects, terrain), time, random, audio, hash, compression, io,
   net, net.channel, tls, http, gpio, i2c, spi, usb, wifi, tracker, machine, x86, dos, xms, process, console, linq - die Zahlen-Parameter, deren Rumpf
   `undefined` weder prüft noch speichert, dazu die Felder und Properties, in die sie gehen. Gefunden dabei: `Http.Url.Parse("http://h:abc/")` gab
   eine URL mit Port `undefined` (jetzt die HttpException). **Danach umgestellt:** graphics, windows, ui, ui.docking, dialogs, circuits, circuits.ui und
   der Rest der Pakete. **Die Prüfung nachgepflegt (der Benutzer: "das sollten wir auch bei Feldern"):** im Paketcode gelten Felder, Properties und
   Rückgaben ohne `defined` wie im Code des Programms als "vielleicht undefined" (TypeChecker.Checked), ebenso das Ergebnis einer Methode des Programms,
   die `int` statt `defined int` zurückgibt; `trust x` gilt auch für einen Wert unbekannten Typs; `List`/`Dictionary`/`HashSet.Count` des Prelude sind
   `defined int`. Alle Bibliotheken bleiben strikt ohne Befund - die Stellen sind umgestellt: Rückgaben (`defined int Read(...)` über alle Überschreibungen
   einheitlich, auch die der Interfaces), Felder ohne Startwert, die nie auf `undefined` getestet werden, Parameter, die in solche Felder gehen; wo ein Wert
   wirklich fehlen kann, ein Test (`TextArea.At`, `Element.PinCoord`: Abbruch mit IndexOutOfBoundsException; `Model.Param`: die Vorgabe) und `trust`; die
   untypisierten Listen der ui (`children`, Tracks) mit typisierten Locals (`Element child = this.children[i]`). Ein Feld ohne Startwert, das jetzt
   `defined` ist, beginnt bei 0 statt bei `undefined`. Gefunden im vollen Testlauf: der Scanner hatte auch 102 lokale Variablen in Methoden zu `defined`
   gemacht (sein Muster für Felder traf jede eingerückte Deklaration) - in http.pages wurde ein fehlender Wert eines JSON-Ereignisses so zur
   ArgumentException (VM: ein Laufzeitfehler, nativ die DestroyedException danach); zurückgenommen, bewusst `defined` bleiben nur Locals, deren Wert
   immer eine Zahl ist (die Skalierung des Systems, die Mauskoordinaten eines Ereignisses). Gemessen (die Vorlage "Desktop" mit ui, nativ, Release, linux): fire-Code von ui 397 -> 357 KB
   (-10 %), graphics 24 -> 22 KB, windows 51 -> 49 KB, die erzeugten Helfer +27 KB, das Programm 2407 -> 2387 KB.
   **Danach:** die Regel gilt auch für Aufrufe der Pakete aus dem Code des Programms (keine neuen Meldungen in den Vorlagen). **Das Herleiten für den
   Code des Programms** (TypeChecker.Derive, docs/spec/TYPES.md): Parameter und Rückgaben der eigenen Methoden und Konstruktoren, denen jeder Aufruf
   eine Zahl gibt, werden wie `defined` geprüft und nativ als C-Zahlen übergeben - ein größter Fixpunkt über Argumente, die Rückgaben anderer Methoden
   oder unveränderte Parameter sind; ausgenommen, was ungesehen aufgerufen werden kann (Aufrufe über `any`, Methoden als Werte oder in Zeichenketten,
   Überschreibungen von Paketmethoden, Konstruktoren von Basisklassen), Programme mit Reflection und Plugins (ein Debug-Build leitet seit DECISIONS D12 her wie ein Release-Build). `FIRE_DERIVE_LOG=1`
   zeigt die Entscheidungen, `FIRE_NO_DERIVE=1` schaltet es ab.
   **Aus der Arbeitsliste (Punkt 2 der Reihenfolge):** *Besitz ohne Aufruftiefe* war schon umgesetzt (der Besitz-Stack `g_argIn`/`MYARGS`: eine
   Methode mit `try TakeTo` hat eine C-Schnittstelle, VM und nativ gleich). *Schlankere Konstruktoren:* im Konstruktor gilt `self` von Anfang an als
   lebendig (eine Prüfung statt einer je Feld), ebenso nach dem ersten Setzen eines Felds von `self` (dos16 "Scene3D Physics": Code 466 -> 465 KB).
   Versucht und wieder verworfen: C-Rümpfe für Konstruktoren (`new X(1.0, 2.0)` mit C-Zahlen) - weder schneller (3 Mio. `new Vec(x, y, z)` und
   1 Mio. Objekte mit Unterobjekt: gleich schnell im Rauschen) noch kleiner (linux "Scene3D Physics" +0,3 KB, dos16 +1 KB: die Funktion mit Values
   vor dem C-Rumpf kostet, was die C-Zahlen sparen).
   *Ebene 2, Getter:* ein Getter mit `defined`-Rückgabe hat einen C-Rumpf, `obj.X` auf einer bekannten Klasse ruft ihn (NATIVE_BACKEND.md); eine
   Schleife mit Properties nativ 105 -> 33 ms und 1,1 KB kleiner. Die Properties von scene3d, effects und physics, deren Getter ein getyptes Native
   liest, sind dafür `defined` (83; die Parameter des Material-Konstruktors und `Body.Dynamic(mass)` mit, damit der Paketcode ohne Befund bleibt;
   im Beispiel "Scene3D Benchmark" `defined bool direct`). "Scene3D Physics": linux -4 KB, dos16 -0,4 KB; mit den Properties von scene3d nativ
   62 -> 22 ms; die Vorlage "Desktop" bleibt gleich. Setter mit C-Rumpf versucht und verworfen (eine Schleife mit einem Setter 14 -> 16 ms, -16 Byte).
   *Weniger Value-Kopien:* die Alias-Slots und die Zeigerkonvention (Größenziele) gab es schon (NATIVE_BACKEND.md "Kopien von Values",
   "Zeigerkonvention"); dazu jetzt die C-Rümpfe: ihre Values per Adresse, ihre C-Zahlen per Wert (`fN_c_p(const Value* self_p, Real P0)`), ihre Hülle
   mit Values ganz per Adresse. dos16 "Scene3D Physics" geladen 565 588 -> 564 692 Byte. Ergebnisse gehen schon heute über den Rückgabepuffer des
   Aufrufers (Watcom), dort bleibt nichts zu holen.
   *spark und scene3d:* die CPU-Last von spark im Leerlauf ist nach dem Benutzer wieder weg (gemessen unter Xvfb: ~5 % eines Kerns im Startfenster).
   Der FPS-Einbruch von scene3d war vorübergehend: dasselbe Programm misst mit dem Stand vom 2.11. (2cccf9bb) und heute gleich (VM Release und Debug,
   nativ, X11, Wine), und der Benutzer misst unter Windows (Intel UHD 620, "Scene3D Benchmark", 1280x720) Software 21, Hardware 31, DirectDrawing
   59 Bilder/s - Software bei 640x480 damit wie früher um 60. Gefunden dabei: DirectDrawing ging unter Windows seit der eigenen Anzeige nicht mehr
   direkt ins Fenster ("0 straight into the window"): ab Windows 8 ist jedes Fenster eines von DirectComposition (`FIRE_NATIVE_DCOMP`), das der
   Vulkan-Weg von scene3d nicht kannte. **Jetzt** wie in graphics: das Gerät importiert Texturen von D3D11 (VK_KHR_external_memory_win32, dieselbe
   LUID), der Presenter zeichnet Szene und Overlay in ein eigenes Bild in der Größe des Framebuffers, kopiert es in die Textur des Fensters und lässt
   die Brücke des Fensters präsentieren (DirectComposition streckt es auf das Fenster) - übersetzt (mingw, -Wall), unter Windows noch nicht gelaufen.

Für alle neuen Ziele: Zielprofile, Toolchain OpenWatcom (`bios16`/`bios32` auch gcc `-m32 -ffreestanding`, `efi-x64` clang/mingw), eine Plattformschicht pro Familie;
Tests ohne Fenster über den seriellen Port bzw. die Konsole: DOSBox-X / dosemu2 (`dos16`, `dos32`, Win 3.11), QEMU (`bios16`/`bios32`; `efi-x64` mit der Firmware OVMF),
9x und NT über QEMU-Images.

**Grafik auf alter Hardware** (Render-Targets der `graphics`-Bibliothek, für `dos16`, `dos32` und `bios16`/`bios32`; `efi-x64` hat nur GOP):

* **MDA** (Text 80x25, monochrom mit Attributen): ein Render-Target für Zeichenzellen; Grafik auf der Monochromkarte über **Hercules** (720x348, 1 Bit).
* **CGA** (Text 40/80x25 in 16 Farben, 320x200 mit 4 Farben aus den beiden Paletten, 640x200 mit 2), **EGA** (320x200 und 640x200/350 mit 16 aus 64 Farben, Bitebenen),
  **VGA** (Mode 13h: 320x200 mit 256, Mode 12h: 640x480 mit 16, Bitebenen) und **VESA** (Framebuffer mit 8/15/16/24/32 Bit).
* Das Render-Target wandelt beim Present in das Layout der Hardware (die verschränkten Bänke der CGA, die Bitebenen der EGA/VGA über Plane-Masken, die Palette in die
  Register der Karte) - nur die geänderten Bereiche.
* Ein eigener **`PackedFramebuffer`** für 1, 2 und 4 Bit pro Pixel (Palette mit 2, 4 und 16 Einträgen) - der `Framebuffer` (RGBA, 8-Bit-Palette) bleibt
  unverändert:
  * gruppiert 8, 4 oder 2 Pixel in ein Byte, das linke Pixel in den oberen Bits (wie CGA, die Ebenen der EGA und Hercules: das Present ist eine Kopie);
  * Spans, Füllen und Blits arbeiten in ganzen Maschinenwörtern (16 bzw. 32 Bit: das Doppelte bzw. Vierfache an Pixeln pro Schritt, die Farbe als wiederholtes
    Muster, Masken nur an den Rändern); Blits mit Versatz tauschen die Bytes (x86 ist Little Endian) oder gehen in Bytes;
  * Zeilen auf die Wortbreite des Ziels gerundet;
  * bei 4 Bit wahlweise *chunky* (2 Pixel pro Byte) oder *planar* (4 Ebenen mit je 1 Bit: das Layout der EGA/VGA-16, jede Ebene bleibt unter 64 KB);
    *planar* ist der Standard auf `dos16` und `bios16`/`bios32` (auch im Bootblock, solange der Code dort noch im Real Mode läuft), sonst *chunky*;
  * dieselbe Zeichen-API wie der `Framebuffer` über eine gemeinsame Schnittstelle; ein Blit zwischen beiden bildet die Farben über die Palette ab.
  Wer auf eine CGA/EGA zeichnet, kann ebenso einen 8-Bit-`Framebuffer` nehmen - das Render-Target bildet dann auf die Farben der Karte ab.

**Hardware-Packages** (für `dos16`, `dos32`, `bios16`/`bios32`, teils `efi-x64`):

* **`machine`** - die Hardware des PCs, auf jedem dieser Ziele gleich: Ports (`In`/`Out` mit 8/16/32 Bit), physischer Speicher (`Peek`/`Poke`, Bereiche abbilden),
  PCI-Konfiguration, CPUID, PIT, CMOS/RTC, Interrupts (Handler eintragen, PIC/EOI, sperren/freigeben). Darunter je Ziel: DOS über die Vektoren von `int 21h`,
  DPMI über die DPMI-Funktionen, `bios16`/`bios32` über eine eigene IDT; EFI ohne Interrupts (Abfragen, Timer-Ereignisse) und PCI über die Protokolle der Firmware.
  Paralleler und serieller Port als Geräte des Gerätemanagers (`devices`).
* Darauf die Dienste der Umgebung: **`dos`** (`int 21h`, `int86`, Speicher und Vektoren von DOS), **`dpmi`** (siehe 4), **`bios`** (`int 10h`/`13h`/`16h`/`1Ah` über den
  Rücksprung in den Real Mode), **`efi`** (Protokolle der Firmware: GOP, Konsole, Variablen, Zeit), **`xms`** (siehe 3).

**Dazwischen, klein:**

* **Umgesetzt (Wunsch des Benutzers): Bit-Hilfen.** `>>>`/`>>>=` (logischer Shift in der Breite des `int` des Programms, `operator>>>` überladbar),
  die Klasse `Bits` (PopCount, Leading/TrailingZeros, Rotate, ReverseBytes/Bits, Extract/Insert, die IEEE-Bits von float 64/32/16 - half precision),
  typisierte Lese- und Schreibzugriffe im Byte-Puffer (`ReadInt8` ... `ReadFloat64`, `Write...`, in der Byte-Reihenfolge des Puffers oder der
  angegebenen) und schnelle Puffer-Operationen (`Fill`, `CopyTo`, `Slice`, `IndexOf`, `Compare`); VM und nativ bitgleich (auch dos16 in DOSBox-X),
  der Typprüfer kennt die Ergebnistypen. Doku: language/03-operators.md "Bit functions", 07-arrays-and-lists.md "Reading and writing numbers".
* **`print` eines float nativ mit einer Stelle zu viel** (gefunden bei den Bit-Hilfen): `print(1.0 / 16777216.0)` gibt in der VM `5.960464477539063E-08`,
  nativ `5.9604644775390625E-08` - die kürzeste Darstellung, die den Wert wieder ergibt, hat 16 Stellen; nativ werden 17 genommen. Klein, aber VM
  und nativ sollen gleich drucken.

* **Breiten pro Programm statt pro Prozess.** `Value.Ints32` und `Value.SingleFloats` sind statisch: Übersetzt der Editor ein Programm, während ein anderes mit
  `#intwidth 32` läuft, schneidet er dessen Konstanten ab. Die Breiten gehören zum Programm und werden über ein Objekt weitergereicht (das Zahlenmodell des Programms:
  der Linker und der Compiler bekommen es ausdrücklich, die VM setzt es für die Threads, auf denen das Programm läuft).
* **Gepackte Arrays nicht entpacken, wo es nicht nötig ist - samt der Natives.** Heute entpackt `arrItems` ein gepacktes Array für immer (16 Byte pro Element).
  * Runtime: JSON, der Debugger und `print` lesen gepackt (`arrElemGet`); eine API für Natives, die gepackte Arrays kennt (`arrGet`/`arrSet` pro Element,
    `arrNumbers(a, E_F32)` für direkten Zugriff auf die Zahlen eines passend typisierten Arrays, sonst null); `ref a[i]` in ein gepacktes Array wird ein Zeiger,
    der den Elementtyp kennt (16-Byte-Wert: das freie Byte; kompakt: im Kasten).
  * Natives: alle Stellen unserer Packages, die ein übergebenes Array lesen oder beschreiben, auf diese API umstellen (rund 80 Aufrufe von `arrItems` in audio,
    circuits, gpio, graphics, i2c, io, net, process, scene3d, spi, time, usb, wifi, windows und der Package-ABI; die Stellen, die ein neues Array füllen, bleiben).
    Grafik und Audio bekommen bei `float[32]`/`int[16]`-Arrays direkt die Zahlen.
  * `arrItems` bleibt nur als Notweg für fremde Natives; ein Test prüft, dass unsere Packages ein gepacktes Array nicht entpacken.
* **Mehrdimensional und Literale gleich gepackt anlegen.** Nur `new int[n]` entsteht heute direkt gepackt; `int m[3][4]`, `new int[3][4]` und `int a[] = [1, 2, 3]`
  legen erst Values an (die ungenutzt im Block bleiben). Der Generator erkennt `NewJagged` / `MakeArrayLiteral` vor `TypeArray` und baut gleich gepackt.
* **Editor:** die Breite von `int` auch im Dialog des nativen Builds (die Projekteigenschaften haben sie schon).
* **Mikrocontroller, schnelle Gewinne:** der GPIO-Simulator (8,4 KB RAM) nicht in die Firmware; kein `double`/`strtod` bei `#floatwidth 32` (~10 KB Flash, auch der
  Faktor der Einheitentabelle als `Real`); AVR: `nearbyint`, `localtime_r` ohne Rückgabe.
* **Ziele:** ESP32-C3/C6 als Varianten von `esp32`; `esp8266` (ESP8266_RTOS_SDK) ist da, ungetestet auf einem Chip; ein generisches Ziel Cortex-M/RISC-V mit FreeRTOS (Vorgaben für STM32F4/H7, RP2040, SAMD51, PIC32);
  AVR und PIC24 später mit einem eigenen kleinen Profil (Konstanten im Flash).
* ~~**Strikte Arrays für Strings und Klassen**~~ (`string a[]`, `Dog a[]`): umgesetzt mit [Arrays mit jedem Typ](#19-arrays-mit-jedem-typ).

## 14. UI-Markup: fehlende Eigenschaften

Oberflächen werden in erster Linie mit `.fxml` gebaut ([UI markup (.fxml)](ui/markup.md)). Einige Eigenschaften, die jedes `UI.Element` hat, kennt das Schema des
Markups (`src/fire.UI.Markup/MarkupSchema.cs`, `Common`) noch nicht - sie gehen heute nur im Code-Behind:

* ~~**`ToolTip`** (Text; `Element.ToolTip`).~~ **Umgesetzt** (29.11.2026, F0 Spur 2): `ToolTip` in `Common` (forge-c und `fire.UI.Markup`), dazu
  `<ContextMenu>` in jedem Element (`Element.SetContextMenu`, [Kontextmenüs](ui/menus.md#context-menus)). Offen: Properties-Fenster und Entwurfsansicht in spark.
* **`Cursor`** (`UI.Cursor`: `Arrow`, `IBeam`, `Hand`, `SizeWE`, ...; `Element.Cursor`) - als Enum-Eigenschaft wie `HorizontalAlign`.
* **Drag & Drop:** `AllowDrop` (bool) und die Ereignisse `OnDragStart(x, y)`, `OnDragOver(data, x, y)`, `OnDrop(data, x, y)`, `OnDragLeave()`,
  `OnDragDone(data, effect)` als Handler (mit Rückgabewert: `UI.DragData` bzw. `UI.DropEffect` - die Handler-Methoden des generierten Codes
  geben heute nichts zurück, das braucht eine Erweiterung von `EventDef`).

Dazu jeweils: Properties-Fenster und Completion in spark, die Entwurfsansicht (ToolTip/Cursor zeigen dort nichts), Tests im Generator.

Ebenfalls hier, weil es vor allem Markup-Fenster trifft: **der oberste Container füllt das Fenster nicht.** `Root.content` ist ein `Panel` mit
Canvas-Anordnung - ein Kind bekommt nur seine Wunschgröße, nur ein ausdrückliches `HorizontalAlign`/`VerticalAlign = Fill` (früher `Stretch`) füllt dort das Fenster, der Standard nicht. Ein `<DockPanel>` oder
`<Grid>` direkt im `<Window>` braucht deshalb `Width`/`Height` (gleich der Fenstergröße) und wächst beim Vergrößern des Fensters nicht mit; nur der
`DockManager` von `ui.docking` rechnet selbst mit `root.width`/`root.height`. Vorschlag: `Root.content` ordnet Kinder ohne feste Größe (und ohne
`Left`/`Top`) wie ein Grid mit einer Zelle an - gestreckt auf die Fenstergröße, mit `Margin` und Ausrichtung; Kinder mit Position bleiben wie heute.

## 15. Arrays statt Byte-Puffer an Natives

**Umgesetzt** (Merge von `native-c`, "safe byte arguments"): Byte-Argumente der Natives werden geprüft (`bytesArg`/`bufferArg`), ein Array aus Zahlen an einem
`byte[]`-Parameter geht als Kopie in einen Puffer, `byte a[] = [...]` legt einen Puffer an; `IO.File.WriteAllBytes("x.bin", [1, 2, 3])` schreibt 3 Bytes.

Gefunden beim Durchgehen der Doku (Branch `doc-2611-1`): ein Array an einem `byte[]`-Parameter eines Packages bringt die VM zum **Absturz**
(Segmentation fault) statt zu einer Exception:

```fire
#import "filesystem"
IO.File.WriteAllBytes("x.bin", [1, 2, 3])        // Segfault
byte data[] = [0x9F]                              // ein typisiertes byte-Array - auch kein Puffer
Spi.Sim.Reply(data)                               // Segfault (ebenso I2C bus.Write(0x10, [1, 2]))
```

`Net.UdpSocket.SendTo([1, 2, 3], ...)` meldet "Bad address". Ursache: Parameter typisieren nicht, was sie bekommen (SPEC 8.4.2), und die Natives
lesen ein Argument mit `bufOf(value)` als Byte-Puffer, ohne die Art zu prüfen (`fire_bridge_spi.h` `fire_spib_checkRange`, i2c, io, ...).

* Sofort: jede Stelle, die `bufOf` auf ein Argument anwendet, prüft die Art (`K_Buffer`) und meldet sonst eine `ArgumentException`
  ("expects a byte buffer (new byte[n]), not an array") - am besten einmal in der Package-ABI für Parameter, die als Puffer deklariert sind.
* Danach: Arrays aus Zahlen und typisierte `byte`-Arrays an einem `byte[]`-Parameter in einen Puffer wandeln (eine Kopie; Ergebnisse, die
  zurückgeschrieben werden - `Read(buffer, ...)` - brauchen dann einen echten Puffer), oder `byte a[] = [...]` legt gleich einen Puffer an. Für
  Nutzer sind beide heute nicht zu unterscheiden.
* Test: jedes Package mit `byte[]`-Parametern bekommt einen Fall mit einem Array (VM und nativ).

## 16. Scene3D für Spiele

Wunsch des Benutzers: mit `scene3d` sollen Spiele möglich werden, bis hinunter auf DOS (Spiele wie Tomb Raider liefen dort). Arbeitsbranch `scene-revamp`,
Basis ist immer `targets` (wird parallel weiterentwickelt; Größen können sich nach Merges ändern). Für alle Punkte gilt: die Größe bleibt unter Kontrolle,
Teile dürfen in Unterpakete (`scene3d.terrain`, `scene3d.models`, `scene3d.effects`, `scene3d.physics`; ein Punkt im Namen geht, siehe `ui.docking`).

**Stand (Analyse):** die Engine ist ein Desktop-Renderer in `float` - pro Pixel 10 interpolierte Werte, Division, Normalisieren, Blinn-Phong mit `sqrtf`/`powf`;
Kamera-Pixel (RGBA), Tiefenpuffer (`float`) und Framebuffer nehmen je 4 Byte pro Pixel (12 Byte; 640x480 = 3,7 MB); Schatten sind standardmäßig an
(1024² `float` = 4 MB je Richtungslicht, 24 MB je Punktlicht); alle Dreiecke eines Bildes werden vor dem Zeichnen gepuffert (`S3dTri` ~200 Byte,
`S3dClipVertex` 48 Byte je Vertex und Objekt); Meshes 32 Byte je Vertex (`float` Position/UV/Normale, `uint32` Indizes). Auf dos16 bleiben neben dem
Programm (~500 KB mit scene3d) nur Bilder um 64x48. Es fehlen: Frustum-Culling pro Objekt und eine Raumstruktur, Nebel/Sichtweite, Hierarchie
(`Parent`), Raycast/Picking, Skybox, LOD, Mipmaps; `Object.Parameters()`/`LightParameters()` legen pro Bild und Objekt ein neues `float[]` an.

**Messung dos16** (Open Watcom 2.0 beta portabel, die 64x48-Szene des Tests, `-Os`, Map von wlink): ~372 KB Code, ~42 KB Daten (Ladegröße 421 KB). Davon
übersetzte fire-Methoden 159 KB - **das Prelude von scene3d allein 122 KB** (`Object.Parameters` 21 KB, `Camera.Render` 18 KB, `Scene.LightParameters` 9 KB,
`Object.Init`/Konstruktoren je 5-8 KB), graphics-Prelude 22 KB; Runtime ~91 KB (Einheiten allein ~10 KB); die C-Engine 54 KB (`s3d_rasterTri` 5 KB,
Schatten ~9 KB); graphics-C 11 KB. Der Speicher ging auf dos16 aus (Wunsch des Benutzers: Schatten auch unter DOS, gern grob aufgelöst; XMS/EMS für dos16 später,
nach Arbeiten auf `targets`).

1. **Größe** (zuerst):
   * **Die Szene lebt in C** (der größte Gewinn): Objekte, Lichter, Kamera und Szene sind Handles auf C-Strukturen, Eigenschaften lesen und schreiben sie
     direkt; `Render` ist ein Aufruf, der in C über die Objekte läuft - keine `float[]` pro Objekt und Bild, kein `Parameters()`, kein `LightParameters()`.
     Die API bleibt gleich; was ein Programm nicht benutzt, fällt beim Weglassen (§11) heraus.
     **Umgesetzt:** Einträge mit Referenzzählern in `fire_bridge_scene3d.h` (Objekt, Licht, Kamera, Szene, Material; Meshes und Texturen gezählt wie sie;
     `__S3DGetF/SetF/SetF3/GetI/GetB/SetI` für die Eigenschaften, `__S3DRender` zeichnet), die Klassen halten nur ihr Handle. Die Bilder sind dieselben (alle
     Prüfsummen von Scene3DTests unverändert, VM == nativ). dos16 (64x48-Szene): Ladegröße 421 KB -> 345 KB (-76 KB), das Prelude von scene3d 122 KB -> 50 KB.
     Unterschied: ein zerstörtes Objekt in einer Szene wird übersprungen; `scene.Objects`/`Lights` sind nur noch zum Lesen.
     **Gefunden** (auf `targets`, nicht scene3d): seit 8ab2aa2 ("Native values: 16 bytes everywhere") stürzen dos16-Programme mit Open Watcom 2.0 beta (portabel,
     Stand 2026-04-23) in DOSBox-X 2024.03 je nach Code mit "Invalid Opcode" (INT 6) ab (`#import "dos"` + `print("free " + Dos.LargestFree() * 16)`; Scene + Object)
     - mit 02e959e laufen dieselben Programme. Außerdem erzeugt der Generator für `sync`/`try` ein `switch` über `int64_t` (`EndFinally`), das Watcom auf 16 Bit
     ablehnt (E1078) - das dos16-Programm des Tests baut so nicht.
   * Die Kamera zeichnet direkt in die Pixel des Framebuffers (heute ein eigenes `byte[w*h*4]` und eine Kopie: 4 Byte pro Pixel weniger).
   * Ein zweiter, schlanker Rasterizer (`Scene.Quality`, eigene Quelle, nur gelinkt, wenn benutzt): 8 Bit mit Palette und Schattierungstabellen direkt in
     einen Paletten-Framebuffer, Tiefe als `uint16`, Licht pro Vertex (Gouraud), Festkomma-Spans mit perspektivischer Korrektur alle 8-16 Pixel. Der
     heutige Renderer bleibt für den Desktop (bytegleiche Tests).
   * **Umgesetzt** (`native/s3d_lean.h`, `RenderMode.Fast`): Licht pro Ecke, Bänder mit `uint16`-Tiefe (24 KB je Band auf 16 Bit), Texturen nearest mit
     perspektivischer Korrektur alle 16 Pixel, Paletten-Framebuffer in ihrer Palette (32 Stufen je Farbe, Tabelle der nächsten Farbe 16x16x16, Texel einmal je
     Palette als Indizes), Transparenz als Dither, Schatten des ersten Richtungslichts (Schattenkarte mit 16-Bit-Tiefen, auf 16 Bit höchstens 128x128 = 32 KB, harte
     Kante); im nativen Build gehen die Bänder direkt in den Framebuffer (keine Kamera-Pixel), in der VM über einen Puffer. VM == nativ, die Bandgröße ändert die
     Pixel nicht. Auf dos16/bios16 ist er der einzige Renderer (`FIRE_S3D_LEAN_ONLY` im Plattformpaket: der volle Renderer wird nicht gebaut). Noch in Festkomma
     nur pro Pixel (die Schritte zwischen den Ecken, Zeilen und 16-Pixel-Stücken sind float).
     **Offen:** 640x480 auf dos16 - der Paletten-Framebuffer selbst hat 300 KB und passt mit dem Programm (~347 KB) nicht in den konventionellen Speicher; dafür
     der Framebuffer in XMS/EMS (nach den Arbeiten auf `targets`) oder eine Kamera, die direkt in den Videospeicher zeichnet (VESA mit Bänken).
   * In Bändern zeichnen: die Dreiecke einmal nach Bändern sortiert, Tiefenpuffer nur für ein Band (640x32 x 2 Byte = 40 KB), das fertige Band geht gleich
     in den Videospeicher (VESA mit Bänken) - so passt 640x480 auch neben ein dos16-Programm.
   * Weniger Code: Schatten, Bumpmapping, Billboards, Threads, Vulkan nur, wenn benutzt (Stripping / Defines).
   * Schatten auch unter DOS: Schattenkarten mit `uint16`-Tiefe und kleiner Auflösung (z. B. 128² = 32 KB je Richtungslicht), im schlanken Rasterizer
     pro Vertex oder pro Span abgefragt.
   * Kompakte Meshes: Positionen `int16` relativ zur Bounding-Box, Normale als Byte (Index in eine eigene Tabelle), Indizes `uint16`, UV `int16` (8-10 statt
     32 Byte je Vertex); Texturen mit Palette (8 Bit) und Mipmaps.
   * XMS (dos16): Ablage für Meshes und Texturen, pro Objekt eingeblendet. dos32 braucht es nicht (flacher Speicher).
   * Culling pro Objekt, Nebel, Hierarchie; die fire-Seite ohne neue Arrays pro Bild.
2. **Heightmaps** (`scene3d.terrain`): `Terrain` aus `byte[]`/`word[]`-Höhen, Zellgröße, Höhenfaktor; in Stücke (32x32) für das Culling. Zwei Modi:
   **smooth** (gemeinsame Vertices, interpolierte Normalen) und **hard** (jede Zelle ein flacher Deckel, senkrechte Wände nur, wo die Nachbarn sich
   unterscheiden, nur die sichtbare Seite). `HeightAt(x, z)` für Physik und Figuren.
   **Umgesetzt** (Unterpaket `scene3d.terrain`, [Terrains](graphics/terrain.md)): `Terrain : Object` aus Bytes (Höhen oder RGBA-Helligkeit), Zahlen-Arrays oder
   einem Bild (`FromImage`); Smooth (gemeinsame Ecken, Diagonale von (i+1, j) nach (i, j+1)) und Hard (Deckel gleicher Höhe gierig zu Rechtecken verschmolzen,
   Wände nur zur niedrigeren Seite, in einer Reihe mit gleichen Höhen ein Quad, der Rand bis 0). Das Mesh macht das C von scene3d (`__S3DTerrain`), das Unterpaket
   ist nur fire. `HeightAt` folgt Position, Skalierung und Drehung um die Hochachse; Texturkoordinaten in Metern. VM == nativ (Scene3DTests), dos16 baut.
   **Offen:** Stücke (Culling, wenn es Culling gibt), LOD, Farben nach Höhe; Speicher der Meshes (32 Byte je Ecke) - kommt mit den kompakten Meshes.
   (Zwischendurch gab ein nativer Build Enum-Werte als Zahl aus - cb6398d/de76901 auf `targets`; mit 2f8b4cc behoben.)
3. **Modelle:** eigenes kompaktes Laufzeitformat (`.f3d`, quantisiert wie oben); Quellen in offenen Formaten (glTF 2.0, OBJ) und im Format des Editors,
   zur Bauzeit von forge umgewandelt (oder in spark exportiert).
   1. **Editor** in spark mit zwei Modi: **Blöcke** (Palette wählen, Modell aus Blöcken; beim Export nur die sichtbaren Flächen, gleiche Nachbarflächen
      verschmolzen) zuerst, danach **CAD** (2D-Ansichten und 3D, Vertex/Kante/Fläche, Extrudieren, Spiegeln).
      **Blöcke umgesetzt:** das Format `.fblocks` (JSON, ein Block je Zeile; Größe, Kante eines Blocks in Metern, Palette, Teile mit Eltern und Drehpunkt) und
      `BlockModel` (fire.Compiler: Text, sichtbare Flächen - keine zwischen Blöcken eines Teils, zwischen Teilen bleiben sie -, gierige Rechtecke je Teil/Farbe/
      Richtung/Schicht, Strahl-Auswahl, `ToF3d`: je Teil ein Teil am Drehpunkt, darunter je Farbe eins); forge macht eine Ressource `x.fblocks` zu .f3d, `forge model
      x.fblocks`. Der Editor in spark (`BlockEditorControl`, *File > New > Block Model*): 3D-Ansicht (orthografisch, drehen/zoomen, Klick setzt einen Block auf die
      Fläche oder den Boden, rechts entfernt, Shift nimmt die Farbe), Schichtansicht (malen/radieren mit Linie zwischen den Punkten, ein Strich ein Undo-Schritt,
      Bild auf/ab), Spiegeln X, Palette (wählen, ändern, hinzu, weg), Teile (neu, Drehpunkt), Größe, Export .f3d, Undo/Redo. Getestet: `FIRE_TESTS_ONLY=blocks`
      (Text, Flächen, Verschmelzen, Umlaufsinn, Strahlen, Datei), Scene3DTests zeichnet eine Blockfigur aus einer Ressource (VM == nativ), der Editor in spark unter
      Xvfb von Hand (Klicks, Striche, Undo/Redo, Speichern).
      **Animationen im Editor umgesetzt:** in `.fblocks` `"animations"` (Name, Länge, Schleife, Schlüssel je Teil: Zeit, Drehung in Grad Ry*Rx*Rz, Verschieben in
      Zellen, Skalieren; dazwischen linear, eine Schleife geht vom letzten zum ersten), `BlockModel.PartPose/PoseMatrices` (um den Drehpunkt, Kinder gehen mit),
      `ToF3d` schreibt je Animation einen Clip (30 fps, Schleifen-Flag je Clip im gemeinsamen Writer). Im Editor eine zweite Leiste: Animation wählen/neu/ändern/
      löschen, Loop, Abspielen, Zeitleiste (Schlüssel des Teils als Rauten, Klick/Ziehen auf 1/30 s), Drehen/Verschieben/Skalieren des Teils zur Zeit - eine
      Änderung setzt einen Schlüssel, Schlüssel löschen; die 3D-Ansicht zeigt die Pose (gebaut wird in der Ruhepose). Getestet: `FIRE_TESTS_ONLY=blocks`
      (Text, Interpolation, Schleife, Drehpunkt, Kinder, Teil entfernt, Clips), Scene3DTests spielt "nod"/"hop" der Blockfigur (VM == nativ), der Editor unter
      Xvfb (Wählen, Zeit, Schlüssel per Eingabe, Abspielen, Speichern).
      **Nachgeholt:** Füllen in der Schicht (`BlockModel.FloodFillLayer`: Fläche gleicher Blöcke oder leerer Zellen über die Seiten), Auswahl einer Box (in der
      Schicht oder durch alle Schichten; im 3D-Bild als Drahtbox) mit Kopieren/Ausschneiden/Einfügen am Zeiger (die Blöcke kommen in den gewählten Teil),
      Löschen, Box füllen (`Copy/Delete/Paste/FillBox`, getestet); die Vorschau mit scene3d selbst (`BlockPreviewWindow`: das Modell als .f3d in der VM gezeichnet,
      auf einem Boden, mit Schatten, mit der gewählten Animation - jedes 1/30 s ein Bild, im Kreis gezeigt; Renderer und Seite wählbar). Unter Xvfb geprüft.
      **CAD umgesetzt:** das Format `.fmesh` (JSON: Palette, Teile und Animationen wie `.fblocks` - Drehpunkte und Verschieben in Metern -, `"vertices"` eine
      Ecke je Zeile, `"faces"` eine Fläche je Zeile `[Farbe, Teil, Ecken...]`, gegen den Uhrzeigersinn von außen) und `MeshModel` (fire.Compiler: Normale nach
      Newell, Kanten, Grundkörper Box/Zylinder/Kugel/Ebene, Verschieben/Drehen/Skalieren, **Extrudieren** einer Region - jede Fläche geht um die Strecke hinaus,
      eine Ecke zweier Flächen also diagonal (d·a/|a|², a das Mittel der Normalen), Wände an der Randkante, eine Region mit freiem Rand behält ihre umgedrehte
      Kopie als Boden -, **Spiegeln** an einer Ebene (als Kopie mit geteilten Ecken auf der Ebene und umgedrehtem Umlauf, oder an Ort und Stelle), Umdrehen,
      Löschen von Ecken/Kanten/Flächen, Verschweißen, Zusammenführen, Kante teilen, Fläche teilen, Fläche aus Ecken (nach außen gedreht), Farbe/Teil entfernen,
      Strahl-Auswahl; `ToF3d`: flache Normalen, Fächer-Dreiecke, je Teil ein Teil am Drehpunkt, darunter je Farbe eins, Clips wie bei den Blöcken). Teile,
      Animationen und Posen teilen sich beide Formate (`BlockModel.ParseParts/ParseAnimations/PoseOf/PoseMatricesOf`). forge nimmt `x.fmesh` als Ressource und
      in `forge model`. Der Editor in spark (`MeshEditorControl`, *File > New > Mesh Model (CAD)*): vier Ansichten (oben, vorn, Seite als Drahtgitter auf einem
      Raster; 3D schattiert, Rückseiten grau; eine groß wählbar; Verschieben/Drehen/Zoomen um den Zeiger), Auswahl von Ecken/Kanten/Flächen (Klick, Shift, Box;
      der Moduswechsel nimmt die Auswahl mit), Ziehen auf dem Raster, Pfeiltasten, Zeichnen einer Fläche in einer 2D-Ansicht, Extrudieren (E), Spiegeln X/Y/Z,
      Umdrehen, Zusammenführen, Verschweißen, Teilen, Fläche, Löschen, Kopieren/Einfügen/Duplizieren, Verschieben/Drehen/Skalieren per Eingabe, Palette (ein Klick
      malt die gewählten Flächen), Teile (neu mit der Auswahl, zuweisen, Drehpunkt), Animationen, Vorschau mit scene3d, Export. Die Animationsleiste, die Palette
      und das Vorschaufenster teilen sich beide Editoren (`ModelAnimationBar`, `ModelPaletteStrip`, `BlockPreviewWindow`); dabei gefunden: ein Klick in die Palette
      kam nie an (ohne Hintergrund traf ihn nichts). Getestet: `FIRE_TESTS_ONLY=mesh` (39 Prüfungen: Text, Körper geschlossen und nach außen, Extrudieren nach
      außen/innen/über eine Kante/einer Ebene, Spiegeln, Löschen, Schweißen, Teilen, Strahlen, Datei), Scene3DTests zeichnet und animiert ein Haus aus einer
      `.fmesh`-Ressource (VM == nativ), der Editor unter Xvfb (Wählen, Extrudieren, Spiegeln, Zeichnen, Ziehen, Undo, Malen, Vorschau).
   2. **Animationen:** ein Modell trägt mehrere benannte Clips (Frames, fps, Schleife), zwischen den Frames interpoliert. Vorschlag: Modelle aus starren
      Teilen mit Hierarchie, ein Frame speichert eine Transformation je Teil (klein, billig); Frames je Vertex optional.
   **Umgesetzt (Format, Import, Animation):** das Format `.f3d` ([Models and animations](graphics/models.md), Byte für Byte in `s3d_model.h`): Teile im Baum
   (Ruhepose T/R/S, Farbe, Mesh mit `int16`-Positionen in der Box des Teils, Normale oktaedrisch in 2 Byte, UV `int16`, Indizes `uint16`: 8/12 Byte je Ecke),
   Clips mit Frames (26 Byte je Teil und Frame). forge macht es aus glTF 2.0 (`ModelConverter`: .gltf mit Data-URIs oder Dateien, .glb; Knoten -> Teile, Meshes,
   Grundfarbe, Matrix zerlegt; Animationen bei 30 fps abgetastet - linear, step, cubic spline), als Ressource beim Bauen (`new Resource("x.glb")`) und mit
   `forge model`. scene3d liest es (`Model.FromBytes/FromResource`), zeichnet die Teile mit der Pose des Clips (Objekt-Matrix mal Teil-Matrix, Normalen-Matrix
   als inverse Transponierte; beide Renderer), `Play`/`Advance`/`AnimationTime`/`Stop`. Test: ein glTF-Roboter (Körper, Arm als Kind, "wave"/"jump"),
   VM == nativ; dos16 baut. **Offen:** die Meshes auch im Speicher kompakt (heute zu `float` entpackt, siehe 16.1 A), Texturen in der Datei, Überblenden
   zwischen Clips, Ereignisse am Ende eines Clips, Skins (Knochen) bewusst nicht.
   (Zwischendurch stürzte der Generator bei Array-Literalen mit mehr als ~60 Elementen ab - 2f8b4cc/6a6c387 auf `targets`; mit 3f14d20 behoben.)
4. **Partikel und Effekte** (`scene3d.effects`): Partikel aus einem festen Pool, als Sprites im Rasterizer (Tiefentest, additiv/Alpha), einfache Parameter
   und Vorgaben (`Fire`, `Smoke`, `Sparks`, `Rain`, `Snow`, `Explosion`). Statt programmierbarer Pixel-Shader Materialeffekte zum Einschalten (laufende UVs,
   Farbrotation über die Palette, Flackern, Wellen auf den Vertices, Toon) und Effekte auf das ganze Bild (Abblenden, Tönung, Nebel); später evtl. eine
   fire-Funktion als Vertex-Shader.
   **Umgesetzt** (Unterpaket `scene3d.effects`, [Partikel und Effekte](graphics/effects.md)): `s3d_effects.h` - je Emitter ein Pool fester Größe
   (32 Byte je Partikel, bis 16000), eigener Zufall (xorshift, `Seed`: VM == nativ), Kegel um eine Richtung, Box als Startfläche, Schwerkraft, Luftwiderstand,
   Farbe/Größe über das Leben; gezeichnet nach den Dreiecken als weiche Scheiben mit Tiefentest (voller Renderer: NDC-z, schlanker: `uint16` je Band,
   über `S3dLean.post`), von fern nach nah, additiv oder überblendet, auch ins Palettenbild. `Emitter : Object` mit Eigenschaften und den Vorgaben
   `Fire`/`Smoke`/`Sparks`/`Rain`/`Snow`/`Explosion` (eine Tabelle in C: das Paket kostet auf dos16 12,7 KB statt 31 KB als fire-Code). In `scene3d`
   selbst: `Scene.Fog(color, start, end)` (der Hintergrund ganz Nebel; im schlanken Renderer 16 Stufen ohne Division je Pixel, für Paletten eine Tabelle
   16 x 256), `Scene.Tint(color, amount)`, `Scene.Advance(dt)`/`Object.Advance(dt)` (Partikel, Animation, `SpinX/Y/Z`, `TextureScrollX/Y`). Test: VM == nativ
   (Software, Fast, Palette, Nebel, Tönung); dos16 baut. Nebel auch im GPU-Renderer (ein letzter Durchgang über
   die Tiefe des Bildes). **Offen:** Partikel im GPU-Renderer mit Tiefe (heute: Partikel und Tönung über dem GPU-Bild), Partikel mit Textur (Funken als Striche, Rauch mit Flocken), Emitter-Richtung im Raum des Objekts, die übrigen Materialeffekte (Farbrotation der
   Palette, Flackern, Wellen, Toon).
5. **Physik** (`scene3d.physics`): einfach, schnell, leicht zu bedienen - Kugel, Box (achsenparallel), Kapsel, Heightfield, statische Meshes; Character
   Controller (Laufen, Springen, Stufen), Raycasts, Trigger; fester Zeitschritt, Gitter als Vorauswahl; mit Einheiten (`Body.Dynamic(mass: 2kg)`,
   `scene.Gravity = 9.81m/s²`) und Vorgaben (`Body.Bouncy`, `Body.Ice`). Starrkörper mit Rotation später.
   **Umgesetzt** (Unterpaket `scene3d.physics`, [Physik](graphics/physics.md)): `s3d_physics.h` - Körper am Objekt-Item (statisch, dynamisch, kinematisch,
   Figur), Formen Box (achsenparallel), Kugel, aufrechte Kapsel, Dreiecke des Objekts in der Welt (xz-Gitter; auch Modelle mit Teilen; neu gebaut, wenn das
   Objekt bewegt/gedreht/skaliert wird) und Terrains über ihre Höhen (die Dreiecke der Zellen unter einem Körper entstehen bei Bedarf, glatt und als Blöcke
   mit Wänden - kein Speicher). Kontakte: Box/Box, rund/Box, rund/rund (Strecken-Abstand), rund/Dreieck (Strecke gegen Dreieck), Box/Dreieck (13 Achsen);
   einseitige Flächen. Schritt 1/60 s in `scene.Advance` (höchstens 8 je Aufruf), drei Durchgänge: Trennen nach Massen, Abprall (unter 0,5 m/s keiner),
   Reibung (Coulomb). Figur: `Walk` setzt die waagerechte Geschwindigkeit, Springen nur am Boden, Stufen (anheben, frei? dann per Strahl auf die Stufe
   setzen - auch bergab ohne Hüpfen), Hänge bis `MaxSlope` ohne Rutschen. Trigger (`Touches`), Raycasts (Kugel, Box, Kapsel, Dreiecke), `scene.Gravity`
   (`class extends Scene`). Die Physik hängt über Funktionszeiger an der Szene: ein Programm ohne Körper ruft nichts davon auf. Test: VM == nativ (Ball,
   Stapel, Figur auf Stufe, Mauer, Sprung, Trigger, Strahlen, Terrain, Aufzug); Beispielprojekt „Scene3D Physics“. **dos16:** die Physik ist ~42 KB C
   (Map-Datei: Gitter 3,9 KB, Höhenfeld 3,8 KB, Box/Dreieck 3 KB, ...) plus ~16 KB fire-Code. Damit ein Programm ohne Physik sie nicht trägt, entfernt der
   Watcom-Linker jetzt unerreichte Segmente (`option eliminate`): eine scene3d-Szene 477 -> 425 KB, mit Effekten 488 -> 436 KB, Hallo-Welt 88 -> 84 KB
   (läuft in DOSBox-X; die bios16-Prüfungen grün).
   **Nachgezogen:** Drehung - dynamische Boxen und Kugeln haben eine Orientierung (Quaternion) und eine Winkelgeschwindigkeit, Trägheit aus Form und
   Masse, die Drehung geht als `RotationX/Y/Z` ins Objekt (Euler wie `s3d_rotationXYZ`). Kontakte mit Punkten: Box/Box über 15 Achsen und dann die
   Gegenfläche an der Bezugsfläche zugeschnitten (bis 2 cm Abstand bleiben Punkte - spekulativ: sie dürfen sich bis zur Berührung nähern), Box/Dreieck
   die Ecken hinter der Fläche, rund/Box im Raum der Box. Löser: Impulse je Punkt mit Hebelarm, innerhalb eines Schritts aufsummiert (Normale nie ziehend,
   Reibung höchstens ihr Anteil), Baumgarte 0,2 über 5 mm Spielraum statt Lageverschiebung für drehende Körper (die Reibung hält dann auch das
   Wegschieben - vorher wanderten Stapel), erst Geschwindigkeiten, dann Kontakte (6 Durchgänge), dann Bewegung. Drei versetzte Kisten stehen und
   schlafen; eine gekippte Kiste legt sich flach (Fehler gefunden: die Tiefen der Dreieckspunkte wurden auf 0 begrenzt - angehobene Ecken stützten).
   Schlafen nach 0,5 s unter 5 cm/s und 0,05 rad/s, Wecken bei Berührung, durch Gelenke, Kinematische, das Programm. Vorauswahl: die Boxen nach x
   sortiert (Sweep), Paare nur mit einem wachen dynamischen Körper. Gelenke: Seil, Stange, Feder (zwei Körper oder Körper und Punkt; `Joint.Rope/Rod/
   Spring`). Test VM == nativ; in DOSBox-X: Kiste fällt gedreht, liegt flach, schläft; Seil hält 2,000 m. **Offen:** Gelenke an anderen Punkten als der
   Mitte, Scharniere, Drehung für Kapseln, die Größe auf dos16 (Physik-C ~55 KB; Vektoren als Zeiger statt Werte), Rollwiderstand. **Gefunden:** scene3d auf
   dos16 hängt in DOSBox-X schon bei zwei `new Object(Template.Box, ...)` (ein Objekt, rohe Natives, graphics allein: alles gut) - auch vor M5
   (23af112), auch ohne `eliminate`; vermutlich die Werte/Felder seit 8ab2aa2 (`targets`).

### 16.1 Offen nach Meilenstein 1 und 2 (Stand `scene-revamp`)

**A. Kompakte Meshes** (Wunsch des Benutzers: festhalten; vor oder mit Meilenstein 3, weil das Modellformat dieselbe Form bekommt):
* **Umgesetzt** (nach Meilenstein 3): `s3d_meshFinish` packt jedes Mesh (`s3d_meshCompact`): Positionen `int16` in der Box, Normalen oktaedrisch in 2 Byte,
  UV `int16` (1/1024; bei größeren Werten skaliert; keine, wenn alle 0), Indizes `uint16` unter 65536 Ecken; die `float`-Arrays gehen. Gelesen über
  `s3d_meshPos/Nrm/Uv/Idx` (voller und schlanker Renderer, Schattenkarten, GPU-Upload entpackt in einen Puffer). Fehlt der Speicher fürs Packen, bleiben die
  floats; `S3D_MESH_FLOAT` behält sie immer. **Gemessen:** Box 912 -> 360 Byte, Kugel (24) 16,7 -> 7,1 KB, Zylinder 4,4 -> 1,8 KB, Terrain 32x32 56 -> 24 KB,
  64x64 226 -> 97 KB (je Ecke 12 Byte plus ~12 Byte Indizes statt 32 + 24). **Pixel:** gegen die float-Meshes in der Testszene (160x120) weichen im
  Software-Renderer 70 von 19200 Pixeln um höchstens 2/255 ab, im schlanken 52 (höchstens 2), im Palettenbild 4 um eine Schattierungsstufe; die
  Prüfsummen der Scene3DTests sind damit bewusst neu (VM == nativ), die Zählungen des dos16-Tests bleiben gleich.
* Noch offen aus A: Texturen mit Palette (8 Bit) und Mipmaps.
* **Heute:** `S3dMesh` hat je Ecke `float` Position (12 Byte), UV (8) und Normale (12) und je Dreieck drei `uint32_t` (12 Byte) - 32 Byte je Ecke plus
  Indizes. Ein Terrain 64x64 (geglättet) braucht so ~220 KB, eine Kugel mit 24 Segmenten ~20 KB; auf dos16 passt davon wenig neben das Programm.
* **Ziel - 8 bis 10 Byte je Ecke:**
  * Position `int16` x 3, quantisiert auf die Bounding-Box des Meshes (`bmin` + q / 65535 * (bmax - bmin); Fehler unter 1/65535 der Ausdehnung);
  * Normale als **ein Byte**: Index in eine feste Tabelle von 256 Richtungen (eigene, gleichmäßig über die Kugel verteilt; nicht übernommen), oder 2 Byte
    (oktaedrisch) für glattere Flächen - zu messen;
  * UV als `int16` x 2 in 1/256 einer Texturbreite (Wiederholung bis 128x), oder gar keine UV, wenn das Mesh keine Textur braucht (ein Flag);
  * Indizes `uint16`, solange das Mesh unter 65536 Ecken hat (sonst `uint32`); Dreiecke mit flacher Normale teilen keine Ecken mehr als nötig.
* **Wo umgerechnet wird:** einmal beim Laden/Erzeugen (`s3d_meshFinish`, Vorlagen, OBJ, Terrain, später `.f3d`); die Renderer lesen die kompakte Form direkt
  (die Transformation nimmt `int16` und die Box, das Licht die Tabelle). Der volle Renderer darf weiter `float` intern haben (der Desktop hat Platz);
  die Bilder des vollen Renderers sollen gleich bleiben - sonst die Prüfsummen bewusst neu festlegen.
* **Messen:** Speicher je Mesh vorher/nachher (Kugel, Box, Terrain 32x32/64x64), Pixel-Abweichung im vollen Renderer, Geschwindigkeit des schlanken.
* Dazu passend: **Texturen mit Palette** (8 Bit je Texel statt 32, heute nur als Kopie für Paletten-Bilder: `S3dTexture.lean`) und **Mipmaps**
  (Ruhe in der Ferne, weniger Cache-Fehler); auf dos16 RGBA-Texturen nach dem Umrechnen verwerfen.

**`defined` im scene3d-Prelude (gemessen, Stand nach M4):** die Hilfsfunktionen mit Zahlen (`S3D.Rgb`, `Rgba`, `Red/Green/Blue`, `Degrees`, `Meters`)
und die drei Geschwindigkeiten (`TextureScrollX/Y`, `Emitter.Speed`) sind `defined` (`S3D.Speed` wieder nicht: sonst warnt der Typprüfer bei jedem
Aufrufer mit einem gewöhnlichen `float : m/s`). Zuerst gemessen: dos16 431 314 -> 430 335 Byte (C-Rümpfe
ohne Values). Dabei fiel ein Generatorfehler auf (Value-Hülle unter `fN` statt `fN_b` auf Zielen, die die Aufruftiefe zählen); `targets` hat ihn mit
1c2af40 grundsätzlich gelöst: ein Programm, das die Aufruftiefe zählt, hat keine C-Rümpfe. scene3d-Programme zählten sie damals immer (`Scene.Add` nimmt mit
`try TakeTo`; seit dem Besitz-Stack auf `targets` nicht mehr: `try TakeTo` geht mit C-Rümpfen) - `defined` war hier darum damals neutral (dos16 431 752 -> 431 766 Byte; nativ und VM ohne messbaren Unterschied). **Nicht** übernommen:
die Handles als `defined int h` (+2,6 KB auf dos16: sie gehen fast nur an Natives, die Values nehmen, und werden dafür neu eingepackt) und die übrigen
Eigenschaften (keine Änderung: Accessoren bekamen keinen C-Rumpf - seit die Getter einen haben, sind die 83 Properties von scene3d, effects und
physics, deren Getter ein getyptes Native liest, `defined`: "Scene3D Physics" linux 797 360 -> 793 264 Byte, dos16 geladen 564 692 -> 564 244, eine
Schleife mit Properties nativ 62 -> 22 ms). Lohnen würde es sich, wenn die Natives C-Zahlen nehmen (`__S3DGetF(int, int)`) und
C-Rümpfe auch neben dem Zählen der Aufruftiefe gingen - Punkte für `targets`. `FIRE_TESTS_ONLY=scene3d` prüft das dos16-C weiter mit.

**Größe nach M5 (gemessen mit `forge build --stats`, dos16, ein Programm mit Szene, Boden, Ball-Körper, Kamera im schlanken Renderer, 60 Bilder):**
Laden 404 -> 366 KB. Die Schritte: (1) die Physik mit Vektoren als Zeiger statt als Werte (auf 16 Bit kopiert jeder Aufruf mit einem `S3dVec3` 12 Byte;
gemessen an einer kleinen Rechnung 263 -> 114 Byte) und `a + b * s` in einem: Physik-C 60,6 -> 51,8 KB; (2) `Camera.Render` auf Zielen mit nur dem schlanken
Renderer (`#if dos16 || bios16`) nur noch der direkte Aufruf: -13 KB (der fire-Code des vollen Wegs und die Lese-/Schreib-Funktionen des Framebuffers);
(3) `Scene.Add/Get/Remove` mit einer Liste der Schlüssel und `listOf`, der Vorlagen-Konstruktor ein Native (`__S3DObjTemplate`): fire-Code von scene3d
33,5 -> 21,4 KB; (4) die Effekte hängen wie die Physik an Funktionszeigern (gesetzt durch einen Emitter oder `Scene.Fog/Tint`): ohne Effekte -11,5 KB.
Dasselbe Programm ohne Physik lädt 321 KB, mit Effekten 329 KB; alle laufen in DOSBox-X. Was bleibt: Laufzeit 76 KB, C-Bibliothek 54 KB, schlanker
Renderer ~25 KB, Physik 52 KB (echte Arbeit: Box/Box, Box/Dreieck, Lösen, Gitter, Höhenfeld), Far Data 36 KB (Konstanten des Programms; die Texte der
scene3d-Preludes daran höchstens 3,5 KB).

**B. Größe und Speicher (Rest von Meilenstein 1):**
* **640x480 auf dos16:** der Paletten-Framebuffer (300 KB) passt mit dem Programm (~347 KB) nicht in den konventionellen Speicher. Wege: (a) eine Kamera, die
  ihre Bänder direkt in den Videospeicher schreibt (VESA 101h mit Bänken; der schlanke Renderer arbeitet schon bandweise), (b) der Framebuffer in XMS/EMS
  (nach den Arbeiten auf `targets`).
* **XMS/EMS auf dos16:** Ablage für Meshes und Texturen, pro Objekt eingeblendet.
* **Festkomma** im schlanken Renderer auch zwischen den Ecken, Zeilen und 16-Pixel-Stücken (heute `float`; auf einem 8086 ohne FPU teuer).
* **Weniger Code im vollen Renderer:** Schatten, Bumpmapping, Billboards, Threads, Vulkan nur, wenn ein Programm sie benutzt (heute nur auf dos16/bios16
  ganz weggelassen, `FIRE_S3D_LEAN_ONLY`).
* Weiter messen und kürzen: `Camera.Render` (~8 KB übersetzt), `Scene.Add` (~7 KB), die Konstruktoren; die Runtime (~91 KB, Einheiten ~10 KB) ist Sache
  von `targets`.

**C. Fehlende Bausteine für Spiele** (aus der Analyse, noch nicht angefangen):
* **Culling pro Objekt** (Bounding-Box gegen das Sichtvolumen) und eine **Raumstruktur** (Räume mit Portalen für Level; ein Gitter für offene Gelände).
* **Nebel / Sichtweite** (billig, versteckt die Far-Plane; im schlanken Renderer über die Schattierungsstufen).
* **Hierarchie** (`obj.Parent`): Teile, die mitgehen (die Waffe in der Hand) - braucht auch die Animation aus Meilenstein 3.
* **Raycast / Picking** (Maus, Schießen; dieselben Strahlen braucht die Physik).
* **Skybox**, **LOD** (gröbere Meshes in der Ferne).
* Schatten im schlanken Renderer: weiche Kante (2x2 gemittelt) und Punktlichter; heute nur das erste Richtungslicht, harte Kante.

**D. Terrains (Rest von Meilenstein 2):**
* große Terrains in **Stücke** teilen (z. B. 32x32), die ohne Sicht wegfallen - sobald es Culling gibt; **LOD** je Stück;
* **Farben nach Höhe** (Gras, Fels, Schnee) ohne Textur; mehrere Texturen nach Höhe/Neigung;
* `HeightAt` bei geneigtem Terrain (Drehung um x/z) und die Neigung des Bodens (`NormalAt`) für Figuren und Physik;
* der Speicher folgt mit A (heute 32 Byte je Ecke und 4 Byte je Höhe für `HeightAt`).

**E. Auf `targets` gefunden** (nicht scene3d; dort zu beheben):
* **Behoben (scene-revamp):** dos16-Programme hatten nur **2 KB Stapel** - `-mstack-size=32768` kommt bei owcc für `-bdos` nicht im Kopf des Programms an
  (die Map: `Stack size: 0800`), wie schon bei win16. Seit die Werte 16 Byte haben (8ab2aa2), läuft der Stapel über, ohne Prüfung (`-fno-stack-check`)
  still: falsche Werte, Hänger, "Invalid Opcode" - je nach Code. Jetzt `option stack=32768` für den Linker (TargetProfile.Pc). Damit laufen in DOSBox-X:
  zwei Objekte aus Vorlagen (vorher Hänger), Körper und Schritte der Physik, die Effekte (Nebel ins Palettenbild), 60 Bilder mit Physik im schlanken
  Renderer.
* ~~dos16-Programme stürzen in DOSBox-X mit "Invalid Opcode" ab~~ - behoben (02e959e und der Stapel oben); scene3d läuft unter DOS.
* Der Generator erzeugt für `sync`/`try` ein `switch` über `int64_t` (`EndFinally`), das Watcom auf 16 Bit ablehnt (E1078).

Reihenfolge: 1 -> 2 -> 3 (Format, Import, Animation) -> 3.1 Blöcke -> 4 -> 5 -> 3.1 CAD (alle umgesetzt); A (kompakte Meshes) vor oder mit 3, B/C/D nach Bedarf dazwischen.

## 17. Mess-Werkzeug für Größe, Speicher und Typisierung

Die Messungen, die bisher von Hand liefen (Linker-Map auswerten, erzeugtes C durchzählen, Heap zur Laufzeit zählen), sollen ein eingebautes Werkzeug werden, z. B.
`forge build ... --stats` (Bericht als Text und JSON neben dem Programm) und ein Laufzeit-Schalter `FIRE_STATS`. Grob:

* **Code nach Herkunft** aus der Linker-Map (Watcom `option map`, GNU `-Wl,-Map`): erzeugter fire-Code (Programm, je Paket, Prelude), Laufzeit (`fire_rt.h` usw.),
  Paket-C, C-Bibliothek, Daten (DGROUP, FAR_DATA, Stack); die größten Funktionen mit ihrer fire-Quelle (`#line`). Bei dos16: Lademodul plus Mindestspeicher
  gegen 640 KB.
* **Typisierung** aus dem Generator: Parameter, Rückgaben, Locals, Globals, Stack-Slots und Felder - als C-Typ, gepackt, schmal oder als Value; Funktionen mit
  C-ABI und **warum nicht** (z. B. Aufruftiefe gezählt, Einheit `any`, Objekt-Parameter).
* **Heap zur Laufzeit** (am Programmende oder auf Abruf): Objekte (Köpfe, Value-Slots nach Inhalt Zahl/undefined/Referenz, gepackte Bytes, ObjExt), Arrays
  (Value-Elemente, gepackte), Puffer, Strings und der Heap der Natives (malloc insgesamt).
* Später: Vergleich zweier Builds (vorher/nachher) und ein Test, der Grenzen hält (z. B. das Beispiel "Scene3D Physics" passt auf dos16 in den Speicher).

**Umgesetzt (erste Stufe):** `forge build ... --engine native --stats` (Linkage `source`, Open Watcom, gcc, clang): Code nach Herkunft aus der Map (erzeugt je Modul,
Hilfsfunktionen des Generators, Laufzeit, Plattform, C je Paket, C-Bibliothek), Daten, Typisierung je Modul (C-Schnittstelle, Parameter, Variablen, Stack-Slots
mit C-Schatten), die Gründe ohne C-Schnittstelle, die größten Funktionen mit ihrem fire-Namen, bei DOS der Speicher zum Laden. Bericht im Log und in
`<programm>.stats.txt`/`.json` (die Map daneben: `.map`). **Umgesetzt seitdem:** der Vergleich zweier Builds (`forge stats vorher.stats.json nachher.stats.json`:
Größe, Code nach Herkunft, Daten, Module, die Funktionen, die sich am meisten geändert haben) und die Linkage `static` (der Code jedes Library-Moduls aus der Map nach
der Bibliothek: Member, Hilfsfunktionen, Kopie der Runtime); die verworfenen Sections der GNU-Map zählen nicht mehr mit (vorher war der Code zu groß).
Der Heap zur Laufzeit: ein Build mit `--stats` (Linkage `source`) berichtet ihn mit `FIRE_STATS=1` am Ende des Hauptprogramms, bevor die Globals gehen
(`fire_heapReport`: die Slot-Tabelle führt dafür die Köpfe - Objekte mit ihren Value-Slots nach Inhalt und gepackten Bytes, Arrays mit Value-Elementen und
gepackten, Puffer, Lambdas, Strings, der Heap der C-Bibliothek mit glibc). Offen: der Bericht auf Abruf (aus dem Programm), mit `static`.

Ausgangswerte (von Hand gemessen, Beispiel "Scene3D Physics", dos16, Watcom `-Os`, `eliminate`): EXE 760 KB, Lademodul 696 KB + 33 KB Mindestspeicher -
**passt nicht in 640 KB**. Code: erzeugt 239 KB (davon `fire_main` 44 KB für 139 Zeilen, `Camera.Render` 17 KB für 30), Paket-C ~190 KB, Laufzeit 84 KB,
C-Bibliothek 65 KB, FAR_DATA 48 KB. Ein Value von 8 statt 16 Byte (nur übersetzt, nicht lauffähig) spart 24 KB (3 %); ohne gezählte Aufruftiefe 27 KB, der
C-ABI greift dann bei 3 von 227 Funktionen. Heap nach 200 Bildern: 32 fire-Objekte mit 103 Value-Slots (1,6 KB), 0 gepackte Bytes - bei 2,4 MB Heap
insgesamt (davon 1 MB Framebuffer, der Rest Engine und Laufzeit).

## 18. Volle Qualifikation mit dem Importnamen

**Umgesetzt** (docs/tools/projects.md "Names of libraries"): Bibliotheken eines Projekts und Pakete, die keine Standardpakete sind. Offen: eine Bibliothek, die für
sich selbst gebaut wird (ihre eigenen Tests), sieht ihre Namen nur kurz (`Parser`, nicht `LibA.Parser`); Vervollständigung und Hover im Editor zeigen die vollen
Namen noch nicht eigens an.

Zwei Bibliotheken (Pakete, Projekte), die beide eine Klasse oder ein Enum gleichen Namens auf oberster Ebene haben (spätestens bei JSON: `Json`,
`Parser`, `Value`), lassen sich heute nicht zusammen benutzen. Gewünscht: der Importname gehört zur vollen Qualifikation - `Raser.Core.Info`,
`Json.Parser` - so dass die Deklarationen auf oberster Ebene auseinandergehalten werden können.

Entwurf:

* Eine Deklaration einer Bibliothek außerhalb jedes `namespace` liegt in einem impliziten Namensraum mit dem Importnamen der Bibliothek; eine,
  die schon in einem Namensraum liegt, der mit dem Importnamen beginnt, bleibt, wie sie ist (`namespace Raser.Core { ... }` wird nicht doppelt).
* `#import "X"` macht die Namen von X außerdem kurz erreichbar (wie ein `#using X`). Haben zwei importierte Bibliotheken denselben kurzen Namen,
  ist er mehrdeutig: ein Fehler, der beide vollen Namen nennt (der eigene Code und die Bibliothek selbst finden ihre eigenen Namen zuerst, wie bei
  Namensräumen heute).
* Folgen, die mitgehen müssen: die Namen in Meldungen, Reflection (`Type.Of`, `Reflect.New("...")`), JSON-Typnamen, die C-Namen im nativen
  Backend und in den Modulen (Linkage static), der Editor (Vervollständigung, Hover). Die Standardpakete behalten ihre Namen (sie sind
  `standard`: ihre Deklarationen bleiben global), damit `Framebuffer`, `DateTime` usw. sich nicht ändern.

## 19. Arrays mit jedem Typ

Grundsatz (Entscheidung des Benutzers): **Arrays sollen mit allen Typen funktionieren, auch mit `defined`.** Eine Deklaration mit Klammern hinter dem
Namen (`T name[]`, `T name[n]`, `T m[][]`) hält für jeden Typ `T` ein Array, das nur Werte dieses Typs (und - ohne `defined` - `undefined`) nimmt,
durch jede Referenz, wie heute die typisierten Arrays aus Zahlen (SPEC 8.4.2).

**Umgesetzt:** die Werttypen `int`, `int[8|16|32|64]`, `float`, `float[8|16|32|64]`, `bool`, `char` (gepackt, nativ eine C-Zahl je Element, Zugriffe
etwa so schnell wie bei einem Puffer), `byte`/`word` als Puffer, und **`defined`** für sie (`defined int a[]`: die Elemente sind nie undefined,
beginnen bei 0, undefined zu speichern ist eine ArgumentException; ArrayElem.DefinedFlag, nativ TU_DEFINED).

**Umgesetzt** (SPEC 8.4.2): **Klassen, Interfaces, Records, `string` und Enums** (`Dog pets[]`, `IShape shapes[]`, `Pt ps[]`, `string names[]`,
`Color cs[]`) als Variable, Feld, Parameter und Global: ein Element nimmt nur Werte dieses Typs (Unterklassen, implementierende Klassen) oder
`undefined`, sonst eine ArgumentException mit derselben Meldung in VM und nativ; ein Array einer anderen Klasse geht nicht in die Deklaration;
eines einer abgeleiteten Klasse schon (Kovarianz, DECISIONS D10) - es behält seinen Elementtyp und prüft weiter, was gespeichert wird. Die Elemente bleiben Values (ArrayElem.Class mit dem Typnamen als Text,
ein Enum mit seinem Schlüssel; nativ E_CLASS/TU_CLASS und eine Tabelle g_arrClasses mit Prüfung, Anzeigename und Nullwert je Typ).
**`defined`** dafür (Entscheidung des Benutzers): `defined string` beginnt bei `""`, ein `defined` Enum beim ersten Wert; `defined Dog pets[]` hat
keinen Nullwert und nimmt nur Arrays, in denen jedes Element gegeben ist (`new Dog[2]` dort ist eine ArgumentException).

**Umgesetzt** (Wunsch des Benutzers, SPEC 8.10b): ebenso **einzelne Werte** - `defined string name` (beginnt bei `""`), `defined Color c` (beim ersten
Wert), `defined Dog pet`, `defined IShape s`: an Parameter, Feld, Property, Rückgabe, Variable, über Reflection und in JSON nie undefined (das Merkmal
steht vorn im DeclaredType-Text, DeclaredType.NonNullOf; nativ prüft ClassGuard es mit, JSON mit JsonFieldInfo.defined 0x41-0x43). Ein Objekt hat keinen
Nullwert (Entscheidung des Benutzers): eine Variable braucht ihren Initialisierer, ein Feld ohne einen setzt jeder Konstruktor als eine seiner Anweisungen,
sonst ein Übersetzungsfehler. Nativ liest der Generator ein solches Feld weiter als „vielleicht undefined“ - mit Absicht: bevor der Konstruktor es
setzt (Feld-Initialisierer, ein Basiskonstruktor, der eine überschriebene Methode ruft), ist es noch undefined, und die gesparte Prüfung wäre ein
Vergleich neben der ohnehin nötigen Prüfung „lebt das Objekt“.

**Umgesetzt:** **Lambdas mit Signatur** (`lambda<int, int> fs[]`, auch `defined`): die Elemente sind Lambdas mit dieser Parameterzahl oder `undefined`
(was auch eine einzelne `lambda<...>`-Deklaration prüft; die Typen der Signatur sind nur Hinweise - DeclaredType.OfLambda, Bedingung `lambda/n`).
Ein Array von Bäumen (`lambda expression<T> es[]`) ist ein Array von `LambdaExpression`. Selektoren (`lambda member<T> xs[]`) bleiben ohne
Elementtyp: ein Selektor ist je nach Art ein anderes Reflection-Objekt.

Dazu im Einzelnen:

* Der Typprüfer kennt den Elementtyp beim Lesen und Schreiben (TC001). **Umgesetzt:** nativ kennt der Generator ihn auch (CppGenerator.ClassArrType:
  KindArr mit ArrayElem.Class und dem Objekttyp der Elemente) - ein gelesenes Element von `Dog pets[]` (Variable, Parameter, Feld) ist ein Dog oder
  undefined: Felder liest er direkt am Platz, Methoden ruft er wie bei einem Feld `Dog d` (eingebettet oder direkt, eine überschriebene über den Verteiler).
* **Typparameter** (`T items[]` in generischem Code): als Feld **umgesetzt** für Zahlen-Typargumente (FieldInfo.ArrayOfParam: jede Zuweisung typisiert
  nach dem Typargument des Objekts, wie `new T[n]`; `List<T>` deklariert so `T items[]`). **Umgesetzt:** auch ein Klassen-, Interface- oder
  string-Typargument typisiert das Array (`List<Dog>`: ein Array von Dog; DeclaredType.ArrayOfTypeArg, nativ TArg.arrClass); `Dictionary<K, V>`/`HashSet<T>`
  deklarieren `K keys[]`/`V vals[]` ebenso. Ein Enum-Typargument ebenso (es trägt zur Laufzeit den Namen des Enums, DECISIONS D4): `T item` nimmt nur
  Werte des Enums, `T items[]` ist ein Array davon.
* **Umgesetzt:** JSON typisiert, was es für ein Feld `Dog pets[]`/`string names[]`/`Color cs[]` liest, wie jede andere Zuweisung (JsonFieldInfo.arrClass;
  `defined Dog must[]` mit einem `null`: die ArgumentException). Mehrdimensional (`Dog grid[][]`) typisiert wie bei den Zahl-Arrays die inneren Arrays.

## 20. `defined` für Felder herleiten: Basisklassen

**Umgesetzt** (SPEC 8.10b): ein Feld der Klassen des Programms, dem jede Zuweisung eine Zahl gibt, wird wie `defined` übersetzt; eines ohne
Initialisierer nur, wenn jeder Konstruktor es als Erstes setzt (vor jedem Aufruf und jedem Lesen) und die Klasse **keine Basisklasse** hat.

Mit JSON und Reflection (Wunsch des Benutzers): ohne Zutun bleibt eine Klasse dann wie deklariert (JSON macht Objekte ohne Konstruktor, `$type`
kann jede Klasse nennen; Reflection erreicht jedes Mitglied per Name); `[InferDefined]` vor der Klasse - auch in einem Paket - schaltet die Herleitung
für sie ein, und was von außen kommt, wird geprüft (Meldung nennt die Herleitung, JSON: fehlend 0, `null` ein Fehler). SPEC 8.10b, TYPES.md.

**Umgesetzt** (Wunsch des Benutzers): auch Klassen mit Basisklasse (TypeChecker.BaseConstructionSafe). Die Konstruktoren und Feld-Initialisierer der
Basisklassen laufen zuerst (auch ohne `: base(...)` der parameterlose); was sie von `this` benutzen - und die Methoden und Properties der Basisklassen,
die sie so erreichen, verfolgt - darf kein Mitglied sein, das die Klasse selbst oder eine von ihr abgeleitete deklariert (eine Überschreibung könnte das
Feld lesen), und `this` geht nicht hinaus. Die Feld-Initialisierer der abgeleiteten Klassen rufen nichts und lesen das Feld nicht. Eine unbekannte
Basisklasse: nicht hergeleitet.

## 21. Typisierte Spezialisierungen generischer Methoden

**Umgesetzt** (SPEC 5.8.1): `undefined Add<int>(defined int item)` neben `Add(T item)` in `class List<T>` - gewählt nach den Typargumenten des
Objekts und den Argumenten (ein `defined`-Parameter nimmt kein undefined; sonst die generische Methode), in der VM bei jedem Aufruf, nativ an der
Aufrufstelle, wenn die Klasse bekannt ist (Test der Typargumente, dann der C-Rumpf), sonst im Trampolin der generischen Methode. `List<int>` und
`List<float>` haben `Add`, `operator[]` (lesen und schreiben) und `Grow` so.

Kennt der Typprüfer die Typargumente des Empfängers (`List<int> l; l[i]`), steht das in einer Seitentabelle des Chunks (Chunk.ReceiverTypeArgs,
kein Befehl): nativ ist das Ergebnis von `l[i]` dann eine Zahl (int oder undefined) - der Rückfall auf die generische Methode wird darauf geprüft.

Gemessen (nativ, Release, 1 Mio., die Maschine war belastet - Instruktionen mit callgrind: 856 → 526 Mio. für den ganzen Lauf):
`List<int>.Add` 61 → etwa 21 ns, `l[i]` 28 → etwa 17 ns, `l[i] = v` etwa 7 ns, `List<float>.Add` etwa 42 → 22 ns (eine Klasse mit
`defined int items[]`: Add 20 ns, Get 3 ns - dort ist das Ergebnis `defined`, der Aufruf wird eingebettet).

Offen:

* `l[i]` noch näher an 3 ns: der Test der Typargumente ist eingebettet (`static inline`). **Umgesetzt:** (1) ein Empfänger, der undefined sein kann -
  ein Parameter `List<int> l` -, nimmt denselben Weg wie ein sicher vorhandener (vorher ging `l[i]` und `l[i] = v` dort über `aget_g`/`aset_g`: der
  allgemeine Zugriff nur noch, wenn er wirklich kein Objekt ist); (2) der C-Rumpf einer kleinen Spezialisierung (`operator[]<int>`, bis 40 Byte
  Bytecode) wird an der Aufrufstelle eingebettet (FIRE_ALWAYS_INLINE). Gemessen mit callgrind, `s = s + l[i]` in einer Methode mit Parameter
  `List<int> l`, je Durchlauf: 225 → 77 Instruktionen. Es bleibt: das Ergebnis ist ein `Value` (int oder undefined - ein Element der Liste kann
  undefined sein), die Prüfungen „lebt die Liste“ und „lebt das Array“ je Zugriff.
* `Grow` kopiert Element für Element (etwa 60 Instruktionen je Element): ein Kopieren der gepackten Daten am Stück. **Umgesetzt:** `__array_copy(src, dst, n)`
  (nativ fire_arrayCopy: ein Block bei gleich gepackten Arrays, sonst wie `dst[i] = src[i]`; VM ArrayCopyMethods) in `Grow<int>`/`Grow<float>` und in
  `__HashTable.Resize`, wenn nichts entfernt wurde - `List<int>.Add` 19 → 15 ns.
* **Umgesetzt:** Methoden mit Ergebnis (`b.Get(i)` mit `defined int Get<int>(defined int i)`) sind an der Aufrufstelle wie `l[i]` typisiert, wenn der
  Typprüfer die Typargumente des Empfängers kennt (Chunk.ReceiverTypeArgs): das Ergebnis ist das der Spezialisierung - eine C-Zahl, wenn ihr Rumpf eine
  gibt -, der Rückfall auf die generische Methode wird darauf geprüft. Dazu erkennt der Generator den Rückgabetyp einer `defined`-Spezialisierung
  (zwei Guards vor dem Return, DeclaredReturn) und `float` ohne Einheit.
* `Dictionary<K, V>`/`HashSet<T>`: **umgesetzt** `K keys[]`/`V vals[]` (nach den Typargumenten typisiert), die Hilfsarrays `defined int`/`defined bool`,
  `HashOf<int, any>`/`Find<int, any>`/`Insert<int, any>` im `__HashTable` (der Platzhalter `any` in Spezialisierungen ist dafür neu), `arraySet`
  schreibt eine Zahl ohne Einheit direkt in ein gepacktes int-/float-Array, `adaptSlot`/`adaptUnit` lassen eine Zahl in ihrer Einheit ohne Aufruf durch.
  `Dictionary<int, int>` mit 200 000 Einträgen (setzen, lesen) und `HashSet<int>` (Add, Contains): 1959 → 1237 Mio. Instruktionen. Offen: der Wert
  geht noch als `any` in die Tabelle (`Insert<int, int>` usw. für die häufigen Paare), `Resize` kopiert Element für Element. **Umgesetzt:**
  `operator[]<int, int>`/`<int, float>` (lesen und schreiben) und `Insert<int, int>`/`<int, float>`; die Spezialisierungen stehen nach Genauigkeit sortiert
  (weniger `any` zuerst); in einer Spezialisierung ist die für `self` gewisse ohne Test der C-Rumpf mit C-Ergebnis (KnownSelfTypeArgs); der Hash eines
  int-Schlüssels ist nativ eine C-Zahl (IntKeyHash). `Dictionary<int, int>` mit 200 000 Einträgen: setzen 355 → 150 ns, lesen 95-140 → 56 ns.
  **Umgesetzt:** (1) der Präfix CopyArgs vor einem Aufruf ließ die Typen der Argumente fallen - `this.Find(key, this.HashOf(key))` ging so mit Values
  über den getesteten Weg; die Typen bleiben, und ein „nicht übernommenes“ Argument, das sicher eine Zahl ist, hindert den C-Rumpf nicht mehr;
  (2) ein Feld `V vals[]` der Basisklasse ist in einer Spezialisierung der abgeleiteten typisiert (`this.vals[at]` in `GetIndex<int, int>` des
  Dictionary: KnownSelfTypeArgs über die Basisklassen); (3) `self` bleibt über Sprünge, Rechnen und Vergleiche mit Zahlen und über Zugriffe auf
  typisierte Arrays hinweg als lebend bekannt (SelfNeutralHere). Gemessen mit callgrind (`Dictionary<int, int>` über einen Parameter, 50 000 setzen,
  250 000 lesen): 210 → 124 Mio. Instruktionen. Es bleibt: `Find` prüft je Kettenglied jedes seiner Arrays (lebt es, ist es gepackt, der Index) -
  etwa 125 Instruktionen je Aufruf; `Resize` nach einem Entfernen verdichtet Eintrag für Eintrag (das ist seine Aufgabe, kein Blockkopieren möglich).
  **Umgesetzt** (danach): (1) `self` bleibt über Bedingungen (`JumpIfFalse` nach `&&`: `truthy` führt keinen Code aus), über ein `ExitScope` ohne
  Listen und über `CheckUnit` einer Zahl hinweg als lebend bekannt - `Find` prüft `self` nicht mehr je Kettenglied; (2) die Prüfung „läuft eine
  Ausnahme ab“ nach einem Elementzugriff steht nur noch im langsamen Zweig (der schnelle kann nicht werfen): 127,6 → 121,2 Mio. Instruktionen.
  (3) **Arrays in Variablen** (Flow.Arrays): ein typisiertes Array, das in eine lokale Variable gespeichert wird, wird einmal geprüft (lebt es, ist
  es typisiert und gepackt, Länge und Daten in C-Hilfsvariablen); solange nur Befehle folgen, die keinen Code ausführen und nichts entpacken
  (Rechnen und Vergleichen mit Zahlen, Sprünge, Feldzugriffe über den Index, Zahlen in typisierte Arrays schreiben, `i++` einer C-Zahl), ist ein
  Element ein Vergleich mit der Länge und ein Laden; nach einem `leave` der Temporären oder einem `TypeArray` werden die bekannten Arrays neu
  geprüft. Eine Schleife `s = s + a[i]` über ein lokales `defined int a[]` (100 x 10 000): 18,5 → 7,5 Mio. Instruktionen. Ausprobiert und
  verworfen: `Find` mit den Arrays in Variablen - die drei Variablen bringen Besitzlisten und `leave` mit, bei Ketten der Länge 1 teurer
  (121 → 195 Mio.). Offen: dasselbe für Arrays aus Feldern von `self` und für Parameter (ihr Typ ist dem Generator oft unbekannt: ein Vergleich
  mit einem unbekannten Wert könnte einen Operator aufrufen).

## 22. Öffentliche Member in PascalCase, paketweise

**Entscheidung des Benutzers:** öffentliche Member (Felder, Properties, Methoden, Konstanten) werden in PascalCase geschrieben. Das ist eine Konvention
für den Stil, ein „ungeschriebenes Gesetz“: der Compiler setzt sie nicht durch, es gibt keine Warnung. Umgestellt sind die Prelude
(`Index`, `Length`, `ExpectedUnit`, `ActualUnit`, `StackFrame.Function/File/Line`) und die Exceptions (`Exception.Message`, das Feld `message`
ist `protected`).

**Erledigt:** `packages/ui.docking` (12.12.2026): 68 verschiedene Namen an 90 Deklarationen (Felder, Properties, Lambdas: `title`, `side`, `manager`, `weight`,
`isHidden`, `leftSize`, `onClose`, `x`/`y`/`root`/`window`/`frame`/`pane` von `FloatHost` ...), mit allen Aufrufern (spark app und seine Tests, das Beispiel
`Docking`, `tests/cases/native/4851`, `docs/ui/docking.md`). Vorgehen: `rename` von `forge serve` (scope `path`, die Aufrufer als Projekte mit der
Bibliothek registriert) für die Deklarationen, danach die Fehler des Typprüfers (TC008) als Orakel für die Stellen, die der Server wegen `var`/`any` nicht
auflöst, und eine Suche nach den alten Namen für das, was dynamisch erreicht wird (`Reflect.Has(item, "overflow")` -> `"Overflow"`, Zugriffe über `any`).
Eine Umbenennung ist keine reine: das Feld `DocumentArea.activeGroup` heißt `CurrentGroup`, weil `ActiveGroup()` (die Methode, die es nachzieht)
schon existiert. Von außen erreicht wird nichts anderes: die fxml-Attribute heißen unverändert `LeftSize`, `Title`, `CanClose`, `ShowText`, `OnClose` ...
(das Schema in `native/forge/markupschema.c` und `src/fire.UI.Markup/MarkupSchema.cs` hatte sie mit `FM_PF(..., "leftSize")` auf die kleinen Felder
abgebildet; jetzt sind es einfach die gleichnamigen Felder, die Abbildung entfällt), die JSON-Schlüssel des Layouts von spark (`"hidden"`, `"side"`,
`"left"` ...) und die i18n-Schlüssel bleiben. `tests/ide/markup-schema-consistency/expected.txt` führt die nun großgeschriebenen Felder ohne
Markup-Attribut (Laufzeitzustand wie `Manager`, `Hosts`, `DragKind`) als `missing`.

**Hinweis zu FXML Phase 3 (12.12.2026, `docs/ROADMAP_FXML.md`):** die Klassen von `packages/ui*`, `markdown` und `ui.host` tragen jetzt `[Markup]`; `forge-c markup-schema` leitet daraus ein Schema ab
(`FIRE_FXML_SCHEMA=derived`). Für die Umstellung von `packages/ui` auf PascalCase heißt das: **jedes öffentliche Feld einer `[Markup]`-Klasse ist ein Attribut**, wenn es nicht `[NoMarkup]` trägt.
Wer ein Feld von `cursor` nach `Cursor` umbenennt, ändert das Schema (der Golden-Test `tests/ide/markup-schema` schlägt fehl - `expected.txt` nach Durchsicht neu schreiben); innere Zustände
(`hover`, `pressed`, Zeiger auf Nachbarn ...) werden beim Umbenennen mit `[NoMarkup]` markiert, sonst erscheinen sie im Markup und in der Vervollständigung. Die Abbildung (`FM_PF`) in `markupschema.c`
entfällt für `ui`, sobald die Tabelle abgelöst ist; bis dahin bleibt `tests/ide/markup-schema-compare/expected-diff.txt` die Liste der gewollten Unterschiede.

**Erledigt** (12.12.2026): `packages/http` - 44 verschiedene Namen an 52 Deklarationen (die Felder von `Http.Response`, `Request`, `Url`, `Headers`, `Client`,
`ServerSettings`, `HttpException`, `Reader`, `WebSocketMessage` ...: `Status`, `Reason`, `Headers`, `Body`, `Stream`, `Method`, `Path`, `Scheme`, `Host`, `Port`,
`Timeout`, `FollowRedirects`, `MaxBodyBytes`, `ShowErrors`, `Code`, `Length` ...), 542 Stellen in 16 Dateien: `http.pages`, `http.rpc`, `mcp`, `tools/ember`
(`github.fire`, `sources.fire`), das Beispiel `Http`, 15 Fälle von `tests/cases/native`, `docs/networking/http.md`. Zwei Felder wurden nicht umbenannt, sondern
**privat**, weil die Property in PascalCase schon da ist: `Http.Context.request` (Property `Request`) und `Http.Session.id` (Property `Id`); die Aufrufer
nehmen die Property. Von außen per Name erreicht wird nichts davon: Header, Routen, Cookies und die JSON-Antworten von rpc/mcp stehen als Text im Code (keine
Serialisierung von Objekten), also blieb jeder Name eines Formats, wie er war.

`packages/data` (12.12.2026): 48 verschiedene Namen an 64 Deklarationen (die Zuordnungs- und Hilfsklassen: `Data.ColumnMap`, `EntityMap`, `RelationMap`, `SessionEntry`,
`Query`, `Migrator`, `MigrationInfo`, `SchemaTable`/`SchemaColumn`/`SchemaIndex`, `Dialect`-Hilfen ...: `Field`, `Column`, `TypeName`, `Key`, `Kind`, `Table`, `Columns`,
`Version`, `Db`, `Session`, `Target`, `Foreign`, `Name`, `Type`, `Nullable` ...), 1 111 Stellen in 6 Dateien (`data`, die Treiber `data.mysql`, `data.postgres`,
`data.sqlite`, `data.sqlserver`, `tests/cases/native/4310`) und `docs/data/README.md`. Zwei Namen weichen ab: `SessionEntry.lent` heißt `IsLent` (die statische Methode
`Lent(...)` gibt es schon) und das Feld `Data.Row.names` ist jetzt privat - `Row.Names()` (die Kopie) ist öffentlich geworden, der Fall 4310 nutzt sie. Die
Felder der Entitäten des Programms sind nicht betroffen: Spalten und Beziehungen werden mit `Reflect.Get/Set` über die Namen der Felder **der Klassen des
Benutzers** gelesen (`ColumnMap.Field` ist nur der Text), die Tabelle `_fire_migrations`, SQL, `.fdata`-Dateien und die JSON-Schlüssel des Modells bleiben, wie sie sind.

`packages/circuits` (12.12.2026): 72 verschiedene Namen an 94 Deklarationen (die Felder von `Element`, `Model`, `PortDefinition`, `Port`, `Part`, `Circuit`,
`Solver`, `Schematic`-Hilfen, der Bauteile und Chips: `Type`, `Name`, `X1`..`Y2`, `Keys`, `Values`, `Pins`, `Part`, `Scope`, `Node`, `V`, `Link`, `Owner`, `Ground`,
`Dt`, `Solver`, `Dirty`, `Model`, `Kind`, `Index`, `Branch` ...), rund 1 450 Stellen in 62 Dateien des Pakets, dazu `circuits.ui`, `tools/spark/ext/circuit`,
`tools/spark/app/testing/f4_circuit_tests.fire`, die Fälle 3240-3435 von `tests/cases/native`, `docs/circuits/README.md`, der Generator von `.biscuit`
(`native/forge/biscuitgenerator.c`, sein C#-Zwilling `src/fire.UI.Markup/BiscuitGenerator.cs`, `packages/forge/native/libforge.c` neu erzeugt) und das
C#-Skript des Editors (`CircuitEditorControl.cs`, `CircuitEditorTests.cs`). Wo schon eine reine Zugriffs-Property in PascalCase neben dem Feld stand
(`Element.Type/Name/Part/Error`, `Model.Name/Kind`, `PortDefinition.*`, `Circuit.Ground`, `Part.Name`, `Port.Name`, `Tube.Model`, `Alongside.Circuit`,
`AudioInput/AudioOutput.Stream/DeviceError`), entfiel die Property: das Feld trägt jetzt den Namen. Abweichende Namen: `Solver.time` heißt `StepTime`
(`Time()` gibt es schon), `Circuit.speed` heißt `OwnSpeed` (Property `Speed`), `AudioInput.amplitude` `AmplitudeRaw` und `AudioOutput.fullScale`
`FullScaleRaw` (Properties `Amplitude`/`FullScale` rechnen um). Nicht umbenannt, sondern **privat**: `AudioInput/AudioOutput.device` (Property `Device`),
`Part.everyStep` (Property `EveryStep`); **protected** statt öffentlich: `Part.ports` (die Aufrufer nehmen `Ports()`; die Bauteile und der erzeugte Code
der Schaltplan-Klassen lesen es als `this.ports`) und `Chip.bits` (Methode `Bits`). Der Generator von `.biscuit` schreibt jetzt `this.Ports()`, `port.Name`,
`.Scope`, `.Part`; seine Liste der reservierten Namen kennt zusätzlich die neuen Namen der Member von `Circuit`/`Part` (`Owner`, `Dt`, `Solver` ...).
Von außen erreicht wird nichts anderes: die Schlüssel der `.biscuit`-Dateien (`type`, `name`, `from`, `to`, `class`, `timeStep`, `speed`, die Eigenschaften der
Elemente wie `resistance`), der Falstad-Import und die i18n-Schlüssel bleiben; Objekte werden nicht serialisiert (`Element.ToJson` und `Schematic` schreiben
und lesen die Schlüssel von Hand). `Reflect`/`Member` nehmen die Member der Bauteile nicht. Das Markup-Schema (`markupschema.c`) enthält keine Felder von
`circuits`, `tests/ide/markup-schema-consistency/expected.txt` bleibt unverändert.

`packages/ui.code` (13.12.2026): 113 verschiedene Namen an 116 Deklarationen (`CodeEditor`, `EditorState`, `Highlighter`, `Folding`/`FoldRegion`, `Diagnostics`,
`Wrapping`, `Search`, `FindBar`, `CompletionList`, `SignatureBox`, `HoverBox` ...), mit allen Aufrufern (spark app und ihre Tests, `packages/markdown`, `tests/cases/native/3219`). `CodeEditor.buffer` ist jetzt `Buffer` (die
gleichnamige Property entfiel, das Attribut `[NoMarkup]` ging aufs Feld), `FindBar.target` bleibt ein **privates** Feld (die Property `Target` hat einen Setter mit Logik),
`CompletionList.top` heißt `FirstRow`, weil `Element.Top` schon existiert (der Server prüft nur die eigene Klasse: das Feld hätte das geerbte Member verdeckt und das
Bild des Popups verschoben - dafür gibt es jetzt eine Kollisionsprüfung gegen Vorfahren und Nachfahren). 24 Felder bekamen `[NoMarkup]` (21 in `CodeEditor`, 3 in `FindBar`).
`tests/ide/markup-schema-consistency/scan.awk` erkennt nun auch Felder mit Feldlänge (`public int Start[]`).

`packages/markdown` (13.12.2026): 98 verschiedene Namen an 111 Deklarationen (`ViewState` 46, `Piece`, `BlockBox`, `Node`, `Deco`, `Delim`, `Bracket`, `Inlines`,
`MarkdownView`); `MarkdownView.vbar` und `.st` haben `[NoMarkup]`. Außerhalb des Pakets gab es keinen Aufrufer.

`packages/ui` (13.12.2026): 229 verschiedene Namen an 280 Deklarationen (275 Felder und Lambdas, 5 Properties: `Element.ax/ay/actualWidth/actualHeight/host/parent/cw/ch`, `Root.theme/renderer/content/onTick/
onResize/onKeyPreview/modifiers/mouseX/clock/resources/...`, `TreeView.nodes/selected`, `TreeNode.value/children/parent`, `ListBox.items/selectedItem`, `Theme.*`, `MenuItem.items`,
`DrawingCanvas.renderer/framebuffer` ...), rund 7 500 Stellen in 147 Dateien: `ui.docking`, `ui.code`, `markdown`, `ui.host`, `circuits.ui`, `assistant`, `dialogs`,
`http.pages`, spark app und seine Tests, `tools/spark/ext`, die Beispiele `Docking`, `UI` und `FxmlBinding`, 16 Fälle von `tests/cases/native`, `docs/ui/*.md`, `docs/spark`,
`docs/images/src`. Wo eine Property in PascalCase schon neben dem Feld stand, entfiel sie: `Element.Cursor` (das Feld `cursor` heißt `Cursor` und bleibt ein Markup-Attribut,
ohne `[NoMarkup]`), `TextBuffer.Length` und `TextBuffer.LineCount`. **Privat** wurden `Root.scaling`, `Root.dark`, `Root.accent` und `Root.accentForeground` (die Properties
`Scaling`, `Dark`, `Accent`, `AccentForeground` haben Logik; die Aufrufer nehmen sie). Abweichende Namen, weil das Wort schon eine Methode oder ein Member der Basisklasse ist:
`MenuItem.separator` -> `IsSeparator` (`Separator()` gibt es), `MenuBar.open` -> `OpenMenu` (`Open()`), `Geometry.glyph` -> `GlyphText` (`Glyph()`), `Root.focusElement` ->
`FocusedElement` (`FocusElement()`). 90 Felder bekamen `[NoMarkup]` (innerer Zustand der Elemente: `Hover`, `Pressed`, `Parent`, `Host`, `Cw`, `Ch`, `ActualWidth`, `Items`, `Children` ...).
Das Markup-Schema ist **unverändert**: `tests/ide/markup-schema/expected.txt` und `markup-schema-compare/expected-diff.txt` blieben gleich; `FM_PF`-Zeilen mit einem kleinen Feld
gab es für `ui` nicht mehr (übrig ist nur das veraltete `FM_PF("SortBy", ..., "sortBy")` von `CollectionView`, ohne Feld, ohne Wirkung). `markup-schema-consistency/expected*.txt` führt die
nun großgeschriebenen Felder ohne Attribut als `missing` und kennt `extra Cursor` & Co. nicht mehr; `declindex/expected-ui.txt` zeigt die Umbenennungen und `@nomarkup`. Anpassung der Generatoren
(`native/forge/fireuigenerator.c`, `src/fire.UI.Markup/FireUiGenerator.cs`, `libforge.c` neu erzeugt): der erzeugte Code schreibt `UIRoot.Resources`, `UIRoot.OnTick` und im
`FxDump` `e.Ax/Ay/ActualWidth/ActualHeight`. Was von außen **per Name** erreicht wird, hat sich dadurch geändert, wo es ein Feld von `ui` trifft: die Pfade einer Bindung mit `ElementName`
(`{Binding SelectedItem.name, ElementName=list}` statt `selectedItem.name`; die Namen im Datenkontext des Benutzers bleiben, wie sie sind) (`Setter.Property`, `Condition.Property`, `Trigger.Conditions` ... sind jetzt gleichnamige Felder; die fxml-Attribute heißen wie vorher). `docs/ui/*.md` und die Beispiele nennen die neuen Namen. Zwei vorbestehende Dinge sind unverändert: der Generator schreibt `style.basedOn = ...` obwohl
`Style.basedOn` privat ist, und `src/fire.Editor/Assistant/assistant.fire` und `tests/ui-bench/typing.fire` rufen eine private statische `Run` (TC012).

**Erledigt** (13.12.2026), je Bereich ein Commit, jeweils mit den Aufrufern:

* `tools/spark/api` und `tools/spark/services`: `EditorBase`/`PanelBase` (`Document`, `Host`), `ServeReply`/`DebugReply.Message`, die Test-Helfer, `docs/spark/API.md`
  und die Vorlagen-Texte von ember. Das Feld `tools` der Editoren bleibt klein, ist aber `protected` (die Zugriffe laufen über die Methoden).
* `tools/spark/ext` (13 Erweiterungen, rund 200 Deklarationen): die `view`-Felder der Editoren und Panels (markdown, stats, packets, profile, hex, datamodel,
  circuit mit `CircuitEditor`/`Toolbox`) bleiben klein und sind `protected`; `BlockEditor.model/layer` ebenso (Zugriff über `Model()`/`Layer()`). Abweichende Namen:
  `ModelEditor.view` und `MarkupEditor.view` -> `Panel`, `StatsView`/`ProfileView.report` -> `ReportText`, `MarkupEditor.drawn` -> `Draws`,
  `DataModelEditor.text/undo/redo` -> `TextView/UndoStack/RedoStack`.
* `tools/spark/app` (rund 415 Deklarationen, 52 Dateien, rund 6 000 Stellen): `Extension.Kind/State/Message` - die Properties entfielen, die Felder tragen den Namen
  (das Datengitter liest sie mit `Member=`); `Document.readOnly` ist privat, die Property `ReadOnly` hat jetzt einen Setter; `Document.text` -> `Content`;
  die private Methode `Workbench.Panels()` -> `ToolWindows()`, `SettingsDialog.Caption(string)` -> `MakeCaption`, die Felder `SettingsDialog.FileTypePicker`/`FontSizeSlider`
  (`FontSize` gehört `UI.Element`), `BreakpointDialog.EnabledBox`, `TemplateDialog.NameBox`, `Debugger.logged` -> `LoggedCount`, `FirstStartDialog.page/plan` -> `PageIndex/InstallPlan`,
  `SetupRun.current` -> `CurrentIndex`, `RefactorDialog.looseFiles` -> `LooseList`, `Renamer.plan` -> `CurrentPlan`, `Runner.target` -> `TargetName`, `ForgeJob.line` -> `OnLine`,
  `SetupActions.run` -> `CurrentRun`, `machineFile` -> `MachineFilePath`, `Splash.status` -> `StatusLabel`. Die Layout-Datei und die Einstellungen von spark (JSON-Schlüssel) sind unverändert.
* `tools/ember` (69 Deklarationen): die private statische `PackageNative.Functions()` heißt `ReadFunctions()`; die Vorlage `spark-extension` erzeugt das Feld `Code` statt `code`.
  Paket- und Registry-Formate (JSON-Schlüssel) sind unverändert.
* `data.memory`, `data.mysql`, `data.postgres`, `data.sqlserver` (96 Deklarationen): wo eine gleichnamige Methode schon stand, heißen die Felder `ChangeCount`, `LastInsertId`
  und (`data.memory`, `MemRun`) `NameList`.
* Die kleinen Pakete (256 Deklarationen): `json`, `compression`, `regex`, `io`, `process`, `net`, `net.channel`, `tls`, `filesystem`, `http.rpc`, `http.pages`, `mcp`, `i18n`,
  `assistant`, `ai`, `ai.agent`, `devices`, `generator`, `gpio`, `i2c`, `spi`, `audio`, `tracker`, `usb`, `wifi`, `dos`, `x86`, `graphics`, `scene3d` (mit `.physics`),
  `circuits.ui`, `ui.host`, `dialogs`, `windows`, dazu `tests/cases/native` (21 Fälle), `tests/retro` (5 Programme), `docs/images/src` und die Dokumentation.
  Abweichende Namen und Entscheidungen: in `compression` entfielen die reinen Lese-Properties von `Zip.Entry`/`Tar.Entry` (`FullName`, `Length`, `CompressedLength`, `Mode`,
  `LinkName`; `Comment` ist privat), `Zip.Archive.open` -> `OpenEntry`, `Tar.Entry.typeFlag` -> `TypeByte` (die Property `TypeFlag` als `char` bleibt); in `usb` entfielen die
  Properties von `DeviceInfo` (`Id`, `VendorId`, `ProductId`, `DeviceClass`, `Manufacturer`, `Product`, `SerialNumber`, `Bus`, `Address`), die früher privaten Felder sind öffentlich;
  `devices`: `Device.owner`, `Device.name`, `Driver.devices` bleiben klein, aber `protected` (Zugriff über `Owner()`, `Name`, `Devices()`); `circuits.ui`: `CircuitView.snap` -> `SnapGrid`;
  `scene3d`: `Model.model` -> `ModelHandle` und `Camera.scene` -> `OwnerScene` (ein Feld, das wie eine Klasse heißt, verdeckt sie im Besitzer). Von außen erreicht wird nichts: JSON-Schlüssel
  (rpc/mcp, `Json`-Knoten, Einstellungen) stehen als Text im Code; `Json.Serialize` nimmt die Feldnamen der Klassen **des Benutzers**, nicht die der Pakete.

**Erledigt - die letzten Reste** (13.12.2026), je Schritt ein Commit mit allen Aufrufern:

* `time`: `TimeSpan.ticks` und `DateTime.ticks` heißen `Ticks`; die gleichnamige Property entfiel (das Feld ist öffentlich). Die Namen liest der native Code: `native/vm/vm_core.c`
  (`ticksIndex`: `vmName(p, "Ticks")`) und `native/forge/gen/cppgenerator2.c` (der Deskriptor der Klasse: `fgFieldIndexOf(g, cls->rc, "Ticks")`; `libforge.c` neu erzeugt); `timeObjTicks`
  (`fire_rt.h`) liest über den Index des Deskriptors und blieb gleich. Die Regel bleibt, wie sie war: **jede** Klasse mit einem ganzzahligen Feld `Ticks` gilt für `Sleep`, `until` und die
  Wartefunktionen als TimeSpan (vorher: mit einem Feld `ticks`). Eine Klasse des Programms mit einem Feld `ticks` wird damit kein TimeSpan mehr; die Zeitwerte der Pakete (`filesystem`, `setup` ...)
  lesen `.Ticks` (jetzt das Feld), sie sind nicht betroffen. Ein Programm, das ein `DateTime` oder `TimeSpan` mit `Json.Serialize` schreibt, bekommt den Schlüssel `Ticks` statt `ticks` (die Felder
  einer Klasse sind die Schlüssel).
* `windows` und `graphics`: `SystemTheme.Embedded/Scale/Dark/Accent/Font/FontSize/Transparency`, `Window.OnCycle`, `Renderer.Scale`, `Brush.Id`, mit den Aufrufern `ui` (`90_root.fire`,
  `65_shapes.fire`, `focus_tests`, `message_tests`), `ui.docking` (`Brush.Id` an vier Stellen), `circuits.ui`, spark (`Workbench.ApplyTheme`), dem Fall `tests/cases/native/3200` und den Dokumenten
  (`docs/graphics/README.md`, `docs/ui/windows.md`, `docs/spec/GRAPHICS_LAYER.md`, `UI_PLATFORM.md`). `Renderer.id` ist privat und bleibt, wie es ist (nur `Brush.id` war öffentlich).
  Das Feld `SystemTheme.Font` heißt nun wie die Klasse `Font` von `graphics`; es verdeckt sie nur in `SystemTheme`, das sie nicht nennt.
* `ui.docking` (Test-Helfer): `Counter.n` -> `Count`, `Workbench.said` -> `Said`; `ui` (Test-Helfer): `Model.name` -> `Name` (der Pfad der Bindung `b.Bind("Text", m, "Name")` ist die Zeichenkette
  des Namens und wurde mitgenommen), `TreeClock.now` -> `Now`.
* Suche nach weiteren öffentlichen Membern mit kleinem Anfangsbuchstaben (`forge-c declindex` über `packages/*`, `tools/spark/*`, `tools/ember` samt `testing/`, ausgewertet mit einem kleinen Skript;
  Fehlalarme: Felder mit Einheit `public defined float:Ohm Name`, die `declindex` abschneidet): übrig waren `SparkApp.Settings.recent/recentSolutions` (Properties) -> `Recent/RecentSolutions` und
  `SparkApp.ExtensionStamp.key/api/ok/error` -> `Key/Api/Ok/Error`. Die Datei `stamp.json` im Cache der Erweiterungen behält ihre Schlüssel (`key`, `api`, `ok`, `error`, `built`): sie werden von Hand
  mit `JsonWriter` geschrieben und mit `GetIgnoreCase` gelesen. Nicht Teil der Pakete und im nächsten Abschnitt umgestellt: die Beispiele (`src/fire.Project/Samples`), `tests/linkage`, `docs/images/src` (Programme
  des Benutzers) und die Prelude (`Resource.id`, `CancellationToken.node`, `Channel.node`).

**Erledigt - Prelude und Programme der Benutzer** (13.12.2026), zwei Schritte mit je einem Commit:

* PC1, Prelude: `Resource.id` -> `Id`, `CancellationToken.node` -> `Node`, `Channel.node` -> `Node` (öffentliche Griffe der Laufzeit), mit den Aufrufern: `__Cancel.Limit` in der Prelude (der Zugriff
  `limit.Node` geht über `any`, den der Typprüfer nicht findet - vier Fälle der Gruppe `native`, 1780, 1790, 1800, 4240, haben ihn gemeldet), `packages/net.channel` (`this.outbox.Node`),
  `docs/stdlib/resources.md`, `tests/cases/native/4770`. Der C-Code, die VM und die Generatoren lesen diese drei Namen nicht (`fgFieldIndexOf`/`vmName` kennen nur `Ticks`, `message`, `items`, `count`,
  `keys`, `values`, `owns`); `libforge.c` blieb unverändert. Privat und deshalb unverändert: `CancellationSource.node`, `Completion.node`, der Parameter `node` der Konstruktoren, `Exception.message`
  (`protected`). Die übrigen Prelude-Klassen und Pakete haben keine öffentlichen Member mit kleinem Anfangsbuchstaben mehr (`declindex` über 413 Dateien).
* PC2, Programme und Beispiele: `src/fire.Project/Samples` (`Docking`, `FxmlBinding` samt `Main.fxml`, `Classes`, `Ownership`, `Threads`, `Actors`, `ThreadsTaking`), `tests/linkage`
  (`boundaries`, `cli`, `lambda-fields`, `library`, `meet`, `static-virtual`, `strip`, `threads`, `plugin-packed`, `plugin-reload`, `plugin-threads`, `plugins`, `plugin-names`),
  `docs/images/src` (`dialog-message.fire`, `shot.fire`, `ui-lists.fire` und `ui-lists/People.fxml` neu aus `docs/ui/lists.md` erzeugt) und die Beispiele in `docs/language/*`, `docs/ui/*`
  (`lists`, `markup`, `styling`), `docs/stdlib/json.md`, `docs/stdlib/resources.md`, `docs/data/README.md` (die Projektionen `Line.Name`, `Total.Customer`). Was nach außen sichtbar wurde und
  angepasst ist: die Zeichenketten für Reflection (`Reflect.Get/Set/Probe`: `"X"`, `"Y"`, `"Factor"`, `"Hits"`, `"Id"`, `"Level"`, `"Title"`), die Bindungen in fxml (`{Binding Name}`,
  `SortBy="Name"`, `Member="Name"`, `Bind(.., "Name")`) und die JSON-Schlüssel von `Json.Serialize` in den Erwartungsdateien `tests/linkage/cli/*.expected` (neuer SHA256),
  `meet/meet.expected`, `plugins/{plugin,units,units-twice,json}.expected`; die JSON-Eingaben der Fälle `boundaries/sln` (`{"X": 3, "Y": 4}`) und `plugins` (`"Id"`) wurden auf die neuen Namen gestellt
  (die Eingabe ist ohnehin ohne Unterscheidung der Groß- und Kleinschreibung gelesen). Umbenennungen, die über die Großschreibung hinausgehen, weil ein Name schon vergeben war oder die
  Klasse verdeckt hätte: `Player.Item` -> `Gear`, `Look.style` -> `Primary`, `Extra` (Feld) -> `Factor` (die Methode `Extra()` gibt es), `Config.grid` -> `Layout`, `Bag.item` -> `Content`,
  `Shape.kind` -> `Variant`, `Board.thickness` -> `ThicknessMm` (die Methode `Thickness()` gibt es). Bewusst unverändert: `tests/linkage/fallback/own.fire` (eine eigene Klasse `Exception` mit `message`, sie prüft den Rückfall auf die
  Prelude), `probe-private` (`protected`), `tcc/small.fire` (private Felder), die Namen der fxml-Elemente (`Name="peopleList"` erzeugt ein kleingeschriebenes Feld im Fenster; auch die erzeugten
  Mitglieder `window` und `dataContext`), `docs/data/README.md` und `designer.md` (Felder der Entitäten: sie sind die Namen der Spalten, eine Umbenennung ändert das Schema und `ToSql`), `docs/spec/*`
  (SPEC 5.1.2 sagt noch „die übrigen Member werden Schritt für Schritt umgestellt“), das Beispiel `word` in `docs/language/01-basics.md` (zeigt ein kontextuelles Schlüsselwort). Ein Fehler
  der Bilder-Programme wurde nebenbei behoben: `docs/images/src/shot.fire` las `ui.framebuffer` über `any` (die Umbenennung von `UI.Root` hatte es verfehlt) -> `ui.Framebuffer.ToPng()`; ebenso
  ein Beispiel in `docs/language/13-ownership.md` (ein Feld ohne `public`, das von außen gelesen wurde: AccessDenied) und in `docs/ui/styling.md` (Settings mit `public`).

Offen (Stand 13.12.2026): nichts mehr in den Paketen, Werkzeugen, der Prelude und den Programmen; Entscheidungen des Benutzers: die kleingeschriebenen fxml-Namen (`Name="peopleList"`, `window`,
`dataContext`) und die Felder der Entitäten in `docs/data`. Was von außen per Name erreicht wird (JSON-Schlüssel,
fxml-Attribute, Reflection, Datenbank-Spalten), wird bei einer künftigen Umstellung nicht stillschweigend umbenannt: dort bleibt der Name des Formats, oder der Schritt nennt die Änderung ausdrücklich.
Werkzeug-Hinweis: `forge serve` löst Aufrufer über `var`/`any` nicht auf (ein Typ, der nur durch `var x = this.dock` bekannt ist) - nach dem `rename` alle
Projekte (auch die Tests: `forge test`, nicht nur `forge bytecode`) mit dem Typprüfer übersetzen und TC008 abarbeiten. Drei Stellen findet der Typprüfer nie und brauchen Suche und Läufe:
Zugriffe auf `any` (`any root = o.host` in `Root.TouchedElement`), bloße Namen in `func ... on x =>` (`solutionTree.nodes` in einem Lambda `on w`) und Programme in Zeichenketten
(`ui.host`-Test, die Ausgabe des Generators in `tests/cases/native/4408`). Außerdem prüft der Server beim Umbenennen nur die eigene Klasse, nicht die Basis- und Abgeleiteten Klassen: ein neuer
Name, den ein Vorfahre schon hat (`Top`, `Length`, `Cursor`), verdeckt ihn still - vorher gegen den Index der Klassen prüfen.

**Werkzeug-Hinweise (aus diesen Schritten):**
* `forge serve` `rename` (scope `path`) löst Aufrufer über `var`/`any` nicht auf, und Lambdas mit `on x => { ... }` dürfen die Member **ohne `this.`** nennen - auch das folgt der Server nicht.
  Er benennt außerdem gleichnamige Konstruktor-Parameter und bloße Bezeichner um (Diff prüfen, zurücknehmen).
* Ein Feld, das wie eine Klasse heißt (`Font`, `Model`, `Scene`), nicht mit dem Server umbenennen (die Klasse wird mitgenommen) und nicht großschreiben, wenn es die Klasse im Besitzer verdeckt.
* Ein Feld kann keine Interface-Property erfüllen (E4065); Feld und Methode oder Property gleichen Namens schließen sich aus; ein Feld einer Unterklasse mit dem Namen eines Basis-Members von `UI.Element`
  (`Name`, `Enabled`, `FontSize`) bricht beim Konstruieren.
* Orakel: für Bibliotheken `forge install-standard` (übersetzt alle Standard-Pakete, die Fehlerzeilen sind genau; vorher die geänderten Pakete nach `dist/Source` kopieren), für Anwendungen und Tests
  `forge test <proj> --filter NurEinNichtVorhandenerName` (übersetzt nur) - TC008 abarbeiten, danach die Fälle und Tests laufen lassen, weil `any` nichts meldet.

## 23. Reflection: lange Namen, JSON-Tabellen

Seit die Reflection des nativen Backends in Tabellen steht (docs/spec/NATIVE_BACKEND.md, „Reflection in Tabellen“):

* **Erledigt (13.12.2026):** der Sortierschlüssel der Namenssuche (`rf_lookup`) und `strIs` verglichen nur die ersten rund 158 UTF-16-Einheiten des Namens
  (ein Name von mehr als 158 Einheiten wurde in der Tabelle nicht gefunden, zwei Namen, die sich erst danach unterscheiden, hätten dieselbe Zeile gehabt). Jetzt
  vergleicht `strCmpUtf8` (die Laufzeit: `strIs`, `rf_nameCmp`) den ganzen Namen und seine Länge, und der Schlüssel, nach dem forge-c die Tabellen sortiert
  (`FgRfKey`), hat keine Grenze mehr; die VM hat sie nie gehabt. Fall: `tests/cases/native/1237-reflection-membernamen-erst-nach-158-zeichen-verschi`
  (zwei Felder und zwei Methoden, 176 gleiche Zeichen, per `Reflect.Get/Set/Has/Call`, `Type.Find`, `Member.Call/Get` und `Json.Serialize/Deserialize`; VM und nativ).
  Tabellengröße und Suche nicht schlechter, gemessen (docs/spec/NATIVE_BACKEND.md, „Reflection in Tabellen“).
* **Später, vielleicht (Entscheidung des Benutzers):** jede Klasse bekommt heute eine JSON-Feldtabelle, weil `Serialize` jedes Objekt nimmt und ein
  JSON-Slot ohne deklarierte Klasse jede Klasse erreicht. Eine Einschränkung wäre eine Änderung der Semantik und käme, wenn überhaupt, als
  **global** einstellbare Option (für das ganze Programm), nicht als Annotation je Klasse.
* **Entschieden, nicht machen:** `rf_call` nicht auf Namen beschränken, die als Literal im Programm stehen (fxml-Handler über `Member.Call`
  bilden Namen zur Laufzeit); die Attribut- und Parameterlisten von `RfMember` nicht weglassen (spark fragt sie ab, kein Gewinn).

## 24. Prüfung über Modulgrenzen (E6003)

Ausgangspunkt (13.12.2026): `spark.circuit` (Checkout) schreibt `this.Schematic.ReadOnly = x` auf einer `UI.CircuitView`, das installierte `circuits.ui` im Store hatte noch `readOnly` -
forge baute ohne Meldung, spark scheiterte beim ersten Zugriff mit `Field 'ReadOnly' does not exist on an instance of 'UI.CircuitView'`. Im Einzelskript wäre es `TC008` gewesen.

* **Befund:** Bibliotheken, Pakete und das Programm werden **nie getrennt** typgeprüft - in jeder Linkage (`source`, `static`, `shared`, `plugin`, VM) liest forge alle Quellen in
  einem Lauf (`fcParseMultiple`, `fcResolve`, `fcTypeCheck`), der Generator teilt das Ergebnis erst danach in Module. Der Typprüfer sah den Fehler also; er meldete ihn nicht, weil er nur die
  Quellen ab `firstUserSource` meldet (die der Bibliotheken und Pakete gelten als beim Bau dieser geprüft). Ein Protokoll je Einheit im Artefakt (`.fireiface`, `.fbc`, `.fireplugin`) wäre
  deshalb nur eine zweite Abschrift derselben Tabelle; es ist nicht gebaut. Was an Artefakten getrennt geprüft wird, deckt schon die Schnittstelle ab: `shared` prüft `fire_abi_<modul>` beim Start,
  ein Plugin beim `Library.Load` die ABI-Hashes der Module (Exitcode 70 bzw. `LibraryException`: „built against another interface of the module“) - dort geht es um Gestalt (Felder, Layout, Signaturen) eines
  fertigen Moduls, hier um den Namen eines Mitglieds, den eine Quelle braucht.
* **Gebaut:** `LinkMiss` (typechecker1.c) hebt auf, was der Typprüfer für eine Quelle **vor** `reportFrom` gemeldet hätte, wenn die Klasse (oder das Interface) aus einem **anderen Modul** ist
  (`FcProcessed.module`, das Prelude ist `core`): fehlendes Feld/Property (lesen, schreiben, `copy x with { .f = }`), fehlende Methode, andere Zahl der Argumente einer Methode, ein Konstruktor
  mit anderer Zahl. Die Regeln sind die des Einzelskripts (vollständig bekannte Klasse, statischer Typ des Empfängers, Basisklassen-Kette über Modulgrenzen, `get_X`/`set_X`, Selektoren und
  Ausdrucksbäume ausgenommen). `fcCheckLinks` (linker.c; aufgerufen nach `fcTypeCheckRun` in linker.c, project/linkplan.c, gen/native.c) macht daraus **E6003**, strict wie lax, ein Fehler je
  Modul, Klasse und Mitglied (der erste Zugriff mit Datei und Zeile), mit dem Weg: Paket im Store → `forge install-standard` (und, wenn es von `Source/` neben forge kommt, dass dieser Ordner älter
  als der Checkout sein kann: `nsStaleNote`, project/standard.c); Bibliothek des Projekts → die beiden passen nicht zueinander; Prelude → dieser forge ist älter als die Quellen.
  Fehler des Typprüfers in den eigenen Quellen kommen zuerst. `forge serve` bleibt unverändert (der Editor meldet nur das Dokument).
* **Nicht geprüft:** `any` und Empfänger ohne statischen Typ, `Reflect.*`, `Type`/`Member`, JSON, Bindungen im Markup (Laufzeit mit eigenen Meldungen); ein Mitglied, das nur eine **Unterklasse**
  hat, bei statischem Typ der Basis (wie im Einzelskript ein Fehler); Zugriffsrechte (`private`/`protected` über Module: `TC012` wird dort ebenfalls nicht gemeldet); Quellen desselben Moduls
  untereinander; Signaturtypen von Überladungen (nur Name und Zahl der Argumente). Ein fehlendes statisches Mitglied meldet schon der Resolver (`E4056`).
* **Kosten:** keine messbare - der Typprüfer läuft ohnehin über alle Quellen, `LinkMiss` wird nur dort gerufen, wo er sonst still einen Fehler verworfen hätte.
* **Tests:** `tests/linkage/member-links` (Feld lesen/schreiben, Property, Methode, Argumentzahl, Konstruktor, Basisklasse eines dritten Moduls, `any`/Reflect - VM, `source`, `static`, `shared`),
  `tests/linkage/stale-package` (ein Standardpaket im Store älter als die Bibliothek, die es benutzt, mit dem Hinweis auf `Source/`; nach `install-standard` geht der Bau durch). Falsche Positive:
  alle 104 Projekte und 531 Skripte mit `#import` des Repositorys und ein Programm mit allen 62 Importen bauen ohne E6003.

## 25. Geschlossene Arrays: Offenes (Stand 13.12.2026)

`new T[n]` ist in jeder Stelle ein geschlossenes, getyptes Array (DECISIONS, Nachtrag Dezember 2026; SPEC 3.1 und 8.4.2). Was daran noch offen ist:

* **Fraglich - Flussverfolgung bei `any`:** `any a = new int[3]; a[0] = "x"` ist heute erst zur Laufzeit ein Fehler (`ArgumentException`), weil die Variable `any` keinen statischen Typ hat. Wäre
  `a` nie neu zugewiesen, könnte der Typprüfer den Typ des Arrays für diese Variable verfolgen und den Fehler schon beim Übersetzen melden. Vorerst reicht die Laufzeitprüfung; der Besitzer überlegt
  sich das Feature noch (Entscheidung vom 13.12.2026: als *fraglich* aufnehmen, nichts bauen).
* **Entschieden und gebaut (13.12.2026): ein statisch bekannt falscher Wert ist ein Fehler.** `TC001` (Variable, Feld, Eigenschaft, Array-Element), `TC002` (Argument, auch der Parameter einer Lambda) und `TC003`
  (Rueckgabe), wo der Typpruefer den Typ des Werts kennt, sind in lax **und** strict ein Fehler (`int n = "x"`, `a[0] = "x"`, Enum <-> `int` ohne Cast); was lax still umwandelt (`int` -> `float`) bleibt still.
  Die Geschwister "Typ nicht bekannt" (`any`, `class`, Element einer rohen `List`) bleiben lax-Warnung / strict-Fehler. Offen geblieben (bewusst nicht angefasst): "A condition must be a 'bool'" (TC001 an
  Bedingungen; seit 14.12.2026 `TC002`, ein Fehler auch lax, DECISIONS Nachtrag 14.12.2026 (5) E), Bereichsgrenzen, `TC006` (Einheit) und Typargumente generischer Methoden sind weiter lax-Warnungen (Empfehlung: dieselbe Regel, wenn der Besitzer es will; Fallout bisher nicht gemessen).
  (DECISIONS Nachtrag 13.12.2026 "ein bekannter Typfehler ist ein Fehler"; docs/tools/errors.md "TCxxx"; Tests types/3021, 3022, native 5351.)
* **Entschieden und gebaut (13.12.2026): ein Array behaelt seinen Elementtyp.** Eine Deklaration typisiert ein Array, das schon einen Elementtyp hat, nicht um (`int` bleibt `int`, `int[8]` bleibt `int[8]`):
  `E4088` wo der Typpruefer beide Typen kennt, sonst die `ArgumentException`; der Zustand "offen" (`Arr.open`, `arrRetypeOpen`, `AE_OpenFlag`) ist entfernt (DECISIONS, SPEC 3.1 und 8.4.2; Tests 2224, 5353, types/3020).

## 26. Private Methoden über Modulgrenzen: nativ wie die VM (Stand 14.12.2026)

Ausgangspunkt: spark baute unter MSVC mit einer Bibliothek je Paket nicht (`LNK2019 fx_mdevices_Device__Append_0` in `mspark_services_disp_Append_1`). Der Dispatcher eines Moduls rief für
eine Unterklasse (`LoopbackDevice : Device`) die **private** Methode der Basisklasse aus einem anderen Modul direkt auf; deren Bibliothek muss sie nicht exportieren.

* **Gebaut (14.12.2026):** `ForeignPrivate`/`ModForeignPrivateCall` (native/forge/gen/moddispatch.c): für eine private Methode eines anderen Moduls erzeugt der Dispatcher nur die Zugriffsprüfung
  (`accessDenied`, wie die VM: `AccessDeniedException`), ein erlaubter Aufrufer geht über `miss_` an die Tabellen des Moduls der Methode. Ebenso die Erweiterungen von Grundtypen
  (`class extends string`) im `call_` und die Accessoren `get_X`/`set_X` in `FieldArms` (cppgenerator2.c). Test: `tests/linkage/private-dispatch` (VM, `static`, `shared`).
* **Offen - eine andere Ausnahme nativ:** ruft Modul B dynamisch (`any`) eine private Methode auf einem Objekt einer Klasse von Modul A auf (keine Unterklasse, die B bedient), geht der Aufruf
  über die Tabellen von A. Beim statischen Linken (`--linkage static`, Bibliotheken für das Programm ausgedünnt) lassen diese Tabellen eine private Methode weg, die A selbst nie mit Namen aufruft:
  nativ kommt dann `MissingMemberException`, die VM wirft `AccessDeniedException`. Ein Fehler ist es in beiden Fällen, nur ein anderer; so war es schon vor dem Fix. Beheben hieße, die Regeln des
  Ausdünnens und der Tabellen zu ändern (z. B. für eine weggelassene private Methode eine Zeile behalten, die nur `accessDenied` wirft). Aufgenommen auf Wunsch des Besitzers (14.12.2026).

## 27. Id-Tabellen der Framebuffer, Renderer und Fonts poolen (ganz hinten)

Entscheidung des Besitzers (Dezember 2026): vorerst **kein Pool**, die Folgen sind gemessen und dokumentiert ([Graphics](graphics/README.md#what-stays-of-a-framebuffer-or-a-renderer-that-is-destroyed-one-slot), [UI: Ownership und Lecks](ui/README.md#families-checked-for-growth)).

* **Stand:** Brushes und Pens geben den Slot einer zerstörten Instanz wieder her (Free-List und Generationszähler in den oberen Bits der Id, `FireGfxIdPool` in `fire_bridge_graphics.h`).
  Die Tabellen der **Framebuffer**, **Renderer** und **Fonts** vergeben jede Id nur einmal: das Objekt (Pixelpuffer, GPU-Zwilling, Renderer, Font) wird beim Zerstören freigegeben, übrig
  bleibt der **Slot** - ein Zeiger (8 Byte auf 64-Bit, 4 auf 32-Bit) je Tabelle, nie je Frame, sondern je geöffnetem Popup mit Oberfläche, Menü (1 Framebuffer + 1 Renderer), je Dialogfenster (2 Framebuffer)
  und je neuer Oberfläche. Gemessen: 2000 Menüs, Menüleisten-Menüs oder Dialoge (640 x 480) ohne Wachstum der Pixelpuffer, 12 bis 16 Byte je Dialog und 16 Byte je Menü; 1 MB nach etwa 65.000 Menüs.
* **Zu tun:** dieselbe Technik für die drei Tabellen - `FireGfxIdPool` je Tabelle, `fire_gfxb_pushPooled`/`fire_gfxb_unpush` statt `fire_gfxb_push`, Ids mit Generationszähler. Dafür müssen alle Stellen, die
  die Ids als reine Indizes lesen, auf `fire_gfxb_slotOf` umgestellt werden: `fire_bridge_graphics.h` (`fire_gfxb_fbOf`, `fire_gfxb_rendererOf`, `FbDestroy`, `RndCreate`, `RndDestroy`, Slicer, die
  Presenter-Hooks `attach`/`detach`), `native/abi/fire_gfx_host.h` (Fenster zeigt einen Framebuffer über seine Nummer; `fire_gfx_host_reset`), die Scene3D-Bridge (`fire_bridge_scene3d.h`, DirectDrawing),
  die Windows-Bridge (`fire_display_c.h`) und die Rückgabe an die VM-Seite; ein Fenster, das eine Nummer hält, darf nach dem Zerstören nicht den nächsten Framebuffer in dem Slot zeigen.
  Danach `libforge.c` neu erzeugen (`--check`), weil die Hostheader in die Bibliothek eingehen.
* **Wann:** wenn ein Programm Monate ohne Neustart läuft und laufend Oberflächen öffnet (Kiosk, Dauerläufer); bis dahin kostet es Bytes, keine Megabytes.


## 28. Kurze Syntax für „Besitz übernehmen und behalten“ (absehbar)

Entscheidung des Besitzers (17.12.2026): Wo ein Setter, eine Methode oder ein Konstruktor ein Objekt-Argument in ein eigenes Feld oder eine eigene Liste legt und es als eigenes behandelt, steht heute oft
die lange Form `try x.TakeTo(this)` gefolgt von `this.field = x` oder `this.list.Add(x)`. Das wird **in absehbarer Zeit auf die kurze Syntax umgestellt**: `this.field = try take x` bzw. `this.list.Add(try take x)`
(Semantik: übernimmt, was dem Aufruf gehört - ein frisches Temporäres oder ein mit `take` übergebenes Objekt -, und lässt eine Variable des Aufrufers beim Aufrufer).

* **Stand:** `try take` im Setter funktioniert in VM und nativ gleich (Tests 5544 bis 5546, [Ownership](language/13-ownership.md)). Umgestellt sind der Lexer des Code-Editors, `ItemsSource`/`SetItems`, `SetDataContext` und
  die scene3d-Setter. Die übrigen Stellen mit der langen Form sind gleichwertig und laufen auf beiden Engines: compression, io (`TextReader`/`TextWriter`), http (`Response.Body`), linq, die circuits-Modelle,
  ui.docking (Icons), json (`Set`) und die `Add`-Methoden der Listen-Controls.
* **Zu tun:** diese Stellen mechanisch auf die kurze Form bringen (jeweils mit den vorhandenen Tests absichern), danach den Hinweis auf die lange Form in der Doku streichen.
* **Offene Entscheidung - Setter von Properties, die ein Lambda nehmen (`OnClick`, Handler, Factory; Stand 17.12.2026):** Die Setter übernehmen das Lambda heute **immer** mit plain `take`
  (`this.OnClick = take onClick`, `ui/60_menus.fire`, `ui/55_inputs.fire`, `ui/12_style.fire`): auch ein Lambda in einer **Variablen des Aufrufers** (`var save = () => ...; item.OnClick = save`) geht an das
  Element, der Aufrufer muss nichts sagen. Die Frage des Besitzers: soll der Setter es mit `try take` übernehmen? Dann wird nur übernommen, was der Aufruf mit Besitz übergibt - ein frisches Lambda
  (`OnClick = () => ...`) oder ein mit `take` übergebenes (`OnClick = take save`); eine Variable des Aufrufers würde nur referenziert und könnte am Ende der Methode des Aufrufers sterben (der Klick träfe ein
  zerstörtes Lambda, `DestroyedException`), bis der Aufrufer `take` schreibt.
  * **Für `try take`:** eine Regel für alle Setter (der Aufrufer stimmt dem Verschieben mit `take` zu; frische Werte gehen immer mit Besitz, Variablen nur, wenn der Aufrufer es sagt).
  * **Für `take`:** der häufige Fall `var f = ...; x.OnClick = f` funktioniert ohne Zusatz; nichts bricht.
  * **Aufwand bei Umstellung:** alle Aufrufer in packages/ und tools/spark durchsehen, die ein Lambda aus einer Variablen übergeben (`take` ergänzen), Tests 5544 bis 5546 und die Lambda-Fälle prüfen.

## 29. Aufwecken der Wartenden beim Ende eines Threads (noch zu evaluieren)

Befund des Exception-Agenten (17.12.2026, in beiden Engines gleich, schon vorher so): Jeder endende Thread weckt **alle** Threads, die auf irgendein Thread-Ende warten (`join`, Warteschlange `g_pendingExc`,
`mainFinish`/`vmThreadsEnd`). Das ist die einfachste korrekte Lösung, kostet bei n gleichzeitig wartenden Threads aber n Weckrufe je endendem Thread, zusammen etwa **O(n²)**; bei Hunderten
schlafender Threads wäre ein Test mit lebenden Threads auf 45 bis 90 s gekommen.

* **Entscheidung des Besitzers (17.12.2026):** nicht jetzt ändern, **als noch zu evaluieren** festhalten. Im normalen Betrieb (einige bis wenige Dutzend Threads) fällt es nicht auf; gemessen wurde es nur
  bis 2.000 lebende Threads, ein Lauf mit 16.000 steht aus (allein das Starten dauert Minuten).
* **Zu evaluieren:** (1) Messung bei 200, 1.000 und 5.000 wartenden Threads (VM und nativ): Zeit des Endes aller Threads, CPU-Last durch Weckrufe; (2) ob gezieltes Wecken (je Thread eine Bedingung oder
  ein Warteobjekt statt eines gemeinsamen Broadcasts) die Zeit senkt und wie groß der Eingriff in die Thread-Verwaltung (`fire_rt.h`, `vm_threads.c`) wäre; (3) ob das Risiko (verlorene Weckrufe, Deadlocks
  beim Programmende, `terminate`) den Nutzen aufwiegt.
