# Roadmap: fire in fire

Die Hauptliste für Sprache, Standardbibliothek, natives Backend und Ziele. Was gebaut ist, steht hier als kurze Zeile mit dem Verweis auf seine Beschreibung; was
offen ist, steht vollständig da. Kleinere Punkte der Sprache: [language/roadmap.md](language/roadmap.md). Eigene Listen haben [spark](ROADMAP_IDE.md),
[das Markup](ROADMAP_FXML.md), [Tasks](ROADMAP_TASKS.md), [Datenbanken](ROADMAP_DATA.md) und [HTTP](ROADMAP_HTTP.md); der Weg von .NET nach C ist
[abgeschlossen](ROADMAP_C_PORT.md).

Das Ziel ist erreicht: forge und die VM sind C (`native/forge`, `native/vm`) und als Package einbindbar, spark und ember sind fire (`tools/spark`, `tools/ember`).

Leitlinien:

* **Packages bleiben Code-only.** Binäres entsteht nur beim Bau auf dem eigenen Rechner (Cache), nie im Package.
* **Neuer nativer Code wird in C geschrieben** (gegen `native/runtime/fire_rt.h`), nicht in C++.
* VM und nativ verhalten sich gleich; jedes Feature bekommt Tests in beiden Engines (`tests/cases`, `forge conformance`).

## Reihenfolge

| Punkt | Stand |
|---|---|
| [Debugging nativer Builds](#8-debugging-nativer-builds-variante-b) | gebaut; offen: WLAN, weitere Chips, wasm, Prüfung auf echter Hardware |
| [Binäre Libraries und dynamisches Laden](#9-binäre-libraries-und-dynamisches-laden) | gebaut; offen: `shared` mit msvc, die Größe mit `static` |
| [Clipboard, Drag & Drop](#10-clipboard-drag--drop) | gebaut; offen: macOS, Wayland in der VM, Bild beim Ziehen nach draußen |
| [Ungenutzten Code weglassen](#11-ungenutzten-code-weglassen) | gebaut; offen: Weglassen in der VM, das minimale `ui`-Programm |
| [Kleine und alte Ziele](#13-kleine-und-alte-ziele) | `dos16`, `dos32`, `win16`, `bios16`, `esp8266` da; offen: `bios32`, `efi-x64`, `win32-legacy`, Grafik alter Hardware |
| [Scene3D für Spiele](#16-scene3d-für-spiele) | gebaut; offen: Raumstruktur, Speicher auf dos16 |
| [Mess-Werkzeug](#17-mess-werkzeug-für-größe-speicher-und-typisierung) | gebaut; offen: Heap-Bericht auf Abruf und mit `static` |
| [Id-Tabellen poolen](#27-id-tabellen-der-framebuffer-renderer-und-fonts-poolen-ganz-hinten) | ganz hinten (Entscheidung des Benutzers) |
| [Kurze Syntax für „Besitz übernehmen und behalten“](#28-kurze-syntax-für-besitz-übernehmen-und-behalten-absehbar) | absehbar |
| [Aufwecken der Wartenden](#29-aufwecken-der-wartenden-beim-ende-eines-threads-noch-zu-evaluieren) | zu evaluieren |

Entscheidung des Benutzers zur Reihenfolge der Reste: aus Generator, Linkage und Größe nur, was wirklich Vorteile bringt; die neuen Ziele können parallel laufen.

## 0. Native-C-Port (Kern)

Gebaut: der Generator erzeugt C11 gegen `fire_rt.h` ([Natives Backend](spec/NATIVE_BACKEND.md)), und die Natives aller Standard-Packages sind C99. `fire_rt_cpp.hpp` und
`fire_platform.hpp` bleiben für Packages, die ihre Natives in C++ schreiben. Offen: macOS und ein ESP32 auf echter Hardware sind ungeprüft (ESP32 im Emulator von
Espressif).

## 1. Echte Enums

Gebaut, mit `flag enum` als Attribut ([Enums](language/10-enums-and-namespaces.md)).

## 2. Benannte Argumente

Gebaut ([Klassen](language/08-classes.md)).

## 3. Dictionary / HashSet, Besitz mit `Owns`

Gebaut ([Arrays und Listen](language/07-arrays-and-lists.md#dictionaries-and-sets-dictionaryk-v-hashsett)). Regel (Wunsch des Benutzers): was dem Container gehört, wird
bei `Remove`, `RemoveAt`, Überschreiben und `Clear` immer zerstört, auch mit `Owns.Explicit`; die Flags entscheiden nur, was er übernimmt.

## 4. Kommandozeilenargumente und Umgebungsvariablen

Gebaut (`Environment`, [Standardbibliothek](language/19-standard-library.md)). In der VM wirkt `Set` nur auf die Sicht des Programms.

## 5. Prozesse starten, Pipes, Exitcodes

Gebaut ([Processes](stdlib/process.md)).

## 6. SHA-256

Gebaut: Paket `hash` ([Hash functions](stdlib/hash.md)). Keine Anbindung an mbedTLS/OpenSSL: die eigene Fassung ist überall gleich und schnell genug.

## 7. Zip / Deflate

Gebaut: Paket `compression` mit Zip64 und Tar ([Compression and Zip](stdlib/compression.md)).

## 8. Debugging nativer Builds (Variante B)

Gebaut: ein Debug-Agent im nativen Debug-Build auf jedem Ziel, ohne gdb/lldb ([Debug-Protokoll](spec/NATIVE_DEBUG_PROTOCOL.md),
[Natives Backend](spec/NATIVE_BACKEND.md)); spark debuggt VM und nativ gleich, ESP32 über die serielle Schnittstelle.

**Offen:**

* WLAN (TCP auf dem Board), andere Chips (USB-Serial-JTAG der C3/S3) als eigene Ziele, wasm (über `postMessage`).
* Ungeprüft: ein echtes ESP32-Board (geprüft unter QEMU), msvc auf einem echten Windows (geprüft mit MinGW unter Wine), `idf.py` abbrechen mit echtem ESP-IDF, `set`
  eines Felds mit Probes.
* Nicht vorgesehen: Edit-and-Continue, Auswerten von Ausdrücken, die fire-Code aufrufen.

## 9. Binäre Libraries und dynamisches Laden

Gebaut: `"linkage": "source" | "static" | "shared" | "plugin"` ([Natives Backend](spec/NATIVE_BACKEND.md) "Getrennte Übersetzung: `linkage`" und "Plugins"),
`Library.Load` für C-Bibliotheken und fire-Plugins ([Native code](language/18-native-code.md)), Klassen eines Plugins in VM und nativ.

**Offen:**

* `"shared"` mit msvc (Exporte der Modul-DLLs, Tabellen des Programms, die auf Daten von DLLs zeigen).
* In Plugins: Felder in `class extends` fremder Klassen (der Platz in den Objekten des Programms); benannte Argumente im nativen Programm auf Objekten eines Plugins (die
  Namen und Vorgaben der Parameter fehlen in den Tabellen der Member).
* **Die Größe mit `static`** (bewusst zurückgestellt: schneller bauen geht vor): CLI 2,7 MB statt 226 KB mit `source`, das minimale `ui`-Programm 9,9 MB statt 2,46 MB,
  `print("hi")` 441 KB statt 26 KB. Die Erreichbarkeit der Klassen über die Modulgrenzen ist gebaut; es fehlt die der **Methoden**: die Verteiler und Member-Tabellen
  einer Library zeigen auf alle Methoden ihrer Klassen. Dafür müsste das Programm sie anlegen (Tabellen der Implementierungen je Name, ein indirekter Aufruf im Verteiler
  der Library) und die Schnittstelle je Funktion sagen, was sie ruft. Andere Wege: LTO als Option; Schalter wie Reflection und Probes je Modul statt für alle.
* Ein fertiges `.a` aus dem Cache für ESP-IDF.
* **Der Bau von spark für Windows** (Besitzer, 28.12.2026: 30 bis 60 Minuten auf einem i5-8265U mit 16 GB). DLLs werden jetzt geteilt, die Zahl der Compiler richtet sich nach dem freien Speicher
  ([NATIVE_SPLIT.md](spec/NATIVE_SPLIT.md#was-es-bringt-und-kostet)); auf Windows selbst noch nicht gemessen. Was jetzt am längsten dauert, und was helfen könnte:
  * **Der Generator** (186 s von 428 s, ein Kern, 3 GB): er erzeugt alle Module zweimal, weil die Schalter des Programms erst nach dem ersten Durchgang feststehen. Sie vorher bestimmen; die Module
    nebeneinander erzeugen; die Compiler schon starten, während er läuft.
  * **Module mit eigenen Natives in C** (`circuits`: 44 s, 1,8 GB; mit -O2 5 min, 2,2 GB: die längste Kette) bleiben eine Datei: die Natives in eine eigene Einheit.
  * **Das viele C** (`platform`: 6 MB für 261 KB fire): gcc -O2 braucht dafür gleichmäßig lange, keine einzelne Optimierung fällt auf. Die Stellen, an denen nach `resume` weitergerechnet wird (10 900, eine je
    Aufruf), kosten 20 % der Zeit und 14 % der Größe; ebenso viel Zeit die eingebetteten `retainP`, `releaseP`, `leave`, `leaveT`, `adoptP`, `claimToListP`. Zuerst zu messen: was es zur Laufzeit kostet, sie zu rufen.
* Ein Programm, das eine Klasse einer Library neu deklariert, wird mit `source` gebaut.

## 10. Clipboard, Drag & Drop

Gebaut ([Fenster](ui/windows.md), [User interfaces](ui/README.md), [Grafikschicht](spec/GRAPHICS_LAYER.md)): Text, Bilder und Dateien in der Zwischenablage, Ziehen zwischen
Elementen, aus anderen Programmen und (Windows, X11, Wayland nativ) in andere Programme.

**Offen:**

* Ziehen aus dem Fenster heraus unter macOS (`NSDraggingSession`) und in der VM unter Wayland; dort bleibt ein Ziehen im Fenster (`Window.CanStartDrag()` sagt `false`).
* Wayland-Ziehen nur mit weston (X11-Backend unter Xvfb) getestet, nicht mit GNOME/KDE.
* Das Bild am Zeiger gibt es nur im Fenster: draußen zeigt der Desktop sein eigenes Zeichen (ein Bild für OLE/XDND fehlt).
* Drag-out in der VM unter echtem Windows prüfen (der OLE-Pfad ist nur nativ unter Wine getestet).

## 11. Ungenutzten Code weglassen

Gebaut: die Stufen 0 bis 3 (`"stripping"`, `--stripping`; [Natives Backend](spec/NATIVE_BACKEND.md) "Größe des Programms"), `[Keep]`, `[NotSerializable]`. Gemessen beim Bau:
das minimale `ui`-Programm 7,85 -> 2,29 MB C, `gcc -O2` 140 -> 49 s.

VM und nativ: die VM behält alles. In Stufe 3 unterscheiden sich nur Suchen mit einem Namen, der erst zur Laufzeit entsteht, nach etwas, das das Programm nie erreicht:
nativ ein klarer Fehler, in der VM gefunden. `[Keep]` oder eine kleinere Stufe machen beides gleich.

**Offen:**

* **D - Rapid Type Analysis für den Verteiler** (eine Methode nur, wenn eine Aufrufstelle mit passendem statischen Typ sie erreicht): gemessen, nicht gebaut - im
  `ui`-Programm kennen 81 % der Aufrufstellen über den Verteiler die Klasse schon, der Filter spart höchstens 4 % des Funktionscodes.
* **E - Natives der Bridges in `#if`-Abschnitten** (`graphics`, `windows`, Zwischenablage, Drag & Drop, Bilder, Slicer): nicht gebaut; gcc verwirft nicht benutzte
  `static`-Funktionen schon, der Gewinn läge bei TinyCC und der Größe der Datei.
* **F - Weglassen in der VM** (kleinere Images, schnellerer Start, dann auch dieselben Klassen per Name wie nativ).
* Eine Erreichbarkeit über die Modulgrenzen für vorgebaute Libraries (Abschnitt 9).
* Die Stufen 1 und 2 sind für ein `ui`-Programm fast so groß wie 0: jeder öffentliche Member bzw. jeder Konstruktor jeder Klasse des Packages zieht seinen Code nach.
* Die Erkennung der Literale ist grob (jeder Text der Funktion, die die Reflection ruft); ein Name aus einer Variablen einer anderen Funktion oder einer Datei braucht
  `[Keep]` oder eine kleinere Stufe.
* Was bleibt, ist beim `ui`-Programm echter Code (`UI.Root`); kleiner würde es nur durch weniger Code im Package oder ein `ui`, dessen Teile erst beim Benutzen erreicht werden.
* **Zu prüfen:** das minimale `ui`-Programm ist auf rund 4 MB C in Stufe 3 gewachsen; der Test erlaubt bis 5 MB. Herausfinden, was gewachsen ist (`forge stats`
  vorher/nachher), ob es das minimale Programm wirklich braucht, und die Grenze wieder senken.

## 12. Bau-Reihenfolge der Quellen von Paket-Natives

Gebaut: `{ "file": ..., "order": n }`, die Prüfung mit Datei und Zeile, `"uses"` für Quellen eines anderen Pakets, die Eigenschaften einer C-Datei in spark
([Natives der Pakete](packages/natives.md)).

## 13. Kleine und alte Ziele

Ziel: fire auf Mikrocontrollern ab 32 KB RAM / 128 KB Flash (Cortex-M, ESP32, RISC-V, PIC32), auf DOS (Real Mode und DPMI), Win 3.x, Win9x und NT 3.51 bis XP, und ohne
Betriebssystem auf dem PC (BIOS, UEFI). 8-Bit-PIC nie (Hardware-Stack, kein Daten-Stack bei XC8), AVR nur mit einem eigenen kleinen Profil.

**Gebaut** ([Targets](targets/README.md), [DOS und alte PCs](targets/dos.md), [Natives Backend](spec/NATIVE_BACKEND.md)): `#intwidth 16|32`, `word`, getypte und gepackte Arrays,
der schmale Objektkopf (7,9 % weniger Heap), Inline-C, der eigene Scheduler, `dos16`, `dos32`, `win16`, `bios16`/`bios16-dos`, `esp8266`, die Packages `console`, `machine`, `dos`, `xms`
und `x86`, die Natives eines Packages im Package, skalare Locals, Parameter, Rückgaben und Felder als C-Typen, das Herleiten von `defined`, Bit-Hilfen.

**Offen, Speicher und Werte:**

* **Köpfe der Werte getrennt und schmal speichern** (Vorschlag des Benutzers; Entscheidung: höchstens später). Wo Werte im Speicher hintereinander stehen (gemischte Arrays, Felder,
  Globals, `List`/`Dictionary`), stehen erst X Köpfe und dann X Nutzlasten: 12 oder 10 statt 16 Byte je Wert auf 64 Bit, 6 statt 8 im kompakten Format. Nur im Speicher; in einer
  C-Variablen bleibt das `Value`-Struct. Gemessen nach dem schmalen Objektkopf: weitere 8,6 % (12/16) bis 12,9 % (10/16) des Heaps. Zu klären: Zeiger auf Elemente und Felder zeigen
  auf zwei Stellen; Natives, die `Value*` eines Arrays sehen (`arrItems`), brauchen Zugriffsfunktionen; Debugger und JSON lesen über dieselben.
* Einen Zeiger-Kasten mit Zähler 1 bei `p + 1` weiterschieben statt einen neuen zu holen (wenn eine Messung es zeigt).
* **Gepackte Arrays nicht entpacken, wo es nicht nötig ist.** `arrItems` entpackt ein gepacktes Array für immer (16 Byte pro Element). JSON, Debugger und `print` sollen gepackt lesen
  (`arrElemGet`); eine API für Natives mit direktem Zugriff auf die Zahlen eines passend typisierten Arrays; die Packages darauf umstellen (die Stellen, die ein neues Array füllen,
  bleiben); ein Test, dass unsere Packages ein gepacktes Array nicht entpacken.
* **Mehrdimensional und Literale gleich gepackt anlegen.** Nur `new int[n]` entsteht direkt gepackt; `int m[3][4]`, `new int[3][4]` und `int a[] = [1, 2, 3]` legen erst Values an.
* **`override` eines `protected`-Members, über den Code der Basisklasse gerufen:** geprüft wird gegen die Klasse, die den `override` deklariert, nicht gegen die, die den
  Member einführt (SPEC 5.1.1).
* `word` mit 16 Bit ist auf keinem echten 16-Bit-Rechner geprüft (nur DOSBox-X und auf dem PC mit `wordWidth` 16).

**Offen, Ziele:**

* **Scheduler** ([std/fire_sched.h](../native/platform/std/fire_sched.h)): Boards ohne RTOS (ARM), `bios32`, `win32-legacy`.
* **`dos16`:** die UI; Mode 12h (640x480, 16 Farben, Bitebenen) und die CGA/EGA-Modi; nur geänderte Bereiche schreiben. Der Platz: ein Programm mit der Grafikbibliothek hat rund
  450 KB Code, daneben bleiben ~150 KB Daten (ein RGBA-Puffer 320x200 passt nicht). Mehr erst mit Overlays oder `dos32`.
* **`x86`:** Long Mode aus fire unter DOS auf einem 64-Bit-Rechner prüfen; fire-Code im Protected Mode (eine Funktion, für das 32-Bit-Ziel übersetzt, als Routine mitgegeben).
* **`dos32`:** ein Package **`dpmi`** (Interrupts mit Registersatz, Real-Mode-Aufrufe, Selektoren, DOS-Speicher als Puffer des Programms).
* **`bios16`:** `xms` (das Mini-DOS hat keinen XMS-Treiber), die Grafik.
* **`bios32`:** 32-Bit-Protected-Mode mit flachem Speicher ab 386 (Open Watcom `wcc386`), die Breiten von `dos32`; das Boot-Image schaltet selbst um, BIOS-Dienste über einen kurzen
  Rücksprung in den Real Mode. Zwei Stufen, wählbar (Entscheidung des Benutzers): minimale libc oder darauf ein Mini-DOS. Kein Audio, kein Netz. Tests in QEMU.
* **`efi-x64`:** eine UEFI-Anwendung (PE32+; clang + lld-link oder mingw-w64 ohne CRT), bleibt in den Boot Services: Konsole über ConIn/ConOut, Grafik über den GOP-Framebuffer, Zeit
  über Timer-Ereignisse, Speicher über `AllocatePool`. Keine fire-Threads, kein Audio, keine Dateien, kein Netz. EFI mit 32 Bit nicht. Gemeinsam mit `bios16`/`bios32`: eine
  kleine freistehende C-Bibliothek (Heap aus der Speicherkarte, `snprintf`, Strings, Mathe, `setjmp`).
* **`win16`:** die Zwischenablage von Windows, Ausgabe live in einem Fenster statt am Ende, Dateidialoge.
* **`win32-legacy`:** Win9x, NT 3.51 bis XP (Open Watcom `wcc386`): Synchronisation ohne Vista-APIs, `GetTickCount` statt `GetTickCount64`, eine ANSI/Unicode-Schicht für 9x,
  `inet_addr` statt `inet_pton` (NT 3.51: Winsock 1.1), TLS über mbedTLS statt Schannel, kein USB.
* **Mikrocontroller:** ESP32-C3/C6 als Varianten von `esp32`; `esp8266` auf einem Chip prüfen; ein generisches Ziel Cortex-M/RISC-V mit FreeRTOS (Vorgaben für STM32F4/H7, RP2040,
  SAMD51, PIC32); AVR und PIC24 später mit einem eigenen kleinen Profil (Konstanten im Flash). Schnelle Gewinne: der GPIO-Simulator (8,4 KB RAM) nicht in die Firmware; kein
  `double`/`strtod` bei `#floatwidth 32` (~10 KB Flash, auch der Faktor der Einheitentabelle als `Real`); AVR: `nearbyint`, `localtime_r` ohne Rückgabe.
* **scene3d unter Windows:** der Weg von Vulkan über D3D11 und DirectComposition direkt ins Fenster (DirectDrawing) ist übersetzt, unter Windows aber noch nicht gelaufen.
* Tests ohne Fenster über den seriellen Port bzw. die Konsole: DOSBox-X / dosemu2, QEMU (`efi-x64` mit OVMF), 9x und NT über QEMU-Images.

**Offen, Grafik auf alter Hardware** (Render-Targets der `graphics`-Bibliothek, für `dos16`, `dos32`, `bios16`/`bios32`; `efi-x64` hat nur GOP):

* **MDA** (Text 80x25, monochrom mit Attributen): ein Render-Target für Zeichenzellen; Grafik auf der Monochromkarte über **Hercules** (720x348, 1 Bit).
* **CGA** (Text 40/80x25 in 16 Farben, 320x200 mit 4 Farben aus den beiden Paletten, 640x200 mit 2), **EGA** (320x200 und 640x200/350 mit 16 aus 64 Farben, Bitebenen),
  **VGA** (Mode 12h; Mode 13h ist da) und **VESA** (Framebuffer mit 15/16/24/32 Bit; 8 Bit ist da).
* Das Render-Target wandelt beim Present in das Layout der Hardware (die verschränkten Bänke der CGA, die Bitebenen über Plane-Masken, die Palette in die Register) - nur
  die geänderten Bereiche.
* Ein eigener **`PackedFramebuffer`** für 1, 2 und 4 Bit pro Pixel; der `Framebuffer` bleibt unverändert:
  * das linke Pixel in den oberen Bits (wie CGA, EGA-Ebenen und Hercules: das Present ist eine Kopie);
  * Spans, Füllen und Blits in ganzen Maschinenwörtern, Masken nur an den Rändern; Blits mit Versatz tauschen die Bytes oder gehen in Bytes;
  * Zeilen auf die Wortbreite des Ziels gerundet;
  * bei 4 Bit wahlweise *chunky* (2 Pixel pro Byte) oder *planar* (4 Ebenen, jede unter 64 KB); *planar* ist der Standard auf `dos16` und `bios16`/`bios32`, sonst *chunky*;
  * dieselbe Zeichen-API wie der `Framebuffer`; ein Blit zwischen beiden bildet die Farben über die Palette ab.

**Offen, Hardware-Packages:** `machine` auf `bios16`/`bios32` (eigene IDT) und EFI (ohne Interrupts, PCI über die Firmware); **`dpmi`**; **`bios`** (`int 10h`/`13h`/`16h`/`1Ah`);
**`efi`** (GOP, Konsole, Variablen, Zeit).

## 14. UI-Markup: fehlende Eigenschaften

Gebaut: das Schema ist aus dem Code von `ui` hergeleitet, damit kennt das Markup `ToolTip`, `Cursor`, `ContextMenu`, `AllowDrop` und die Ereignisse von Drag & Drop
([Markup reference](ui/markup_reference.md)). Ein Element füllt das Fenster mit `HorizontalAlign`/`VerticalAlign="Fill"` oder dem Schalter `Docked`
([Filling a Panel or Canvas](ui/containers.md#filling-a-panel-or-canvas)).

## 15. Arrays statt Byte-Puffer an Natives

Gebaut: Byte-Argumente der Natives werden geprüft (`bytesArg`/`bufferArg`, [Natives der Pakete](packages/natives.md)), ein Array aus Zahlen geht als Kopie in einen Puffer,
`byte a[] = [...]` legt einen Puffer an.

## 16. Scene3D für Spiele

Wunsch des Benutzers: mit `scene3d` sollen Spiele möglich werden, bis hinunter auf DOS. Für alle Punkte gilt: die Größe bleibt unter Kontrolle, Teile dürfen in Unterpakete.

**Gebaut:** die Szene in C, der schlanke Renderer (`RenderMode.Fast`), kompakte Meshes, Nebel und Tönung, Hintergrund-Objekte für Himmel (`Object.Background`)
([3D scenes](graphics/3d.md)); [Terrains](graphics/terrain.md); [Modelle](graphics/models.md) (`.f3d`, glTF, `.fblocks`, `.fmesh`) mit Animationen und zwei Editoren in spark;
[Partikel und Effekte](graphics/effects.md); [Physik](graphics/physics.md) mit Drehung, Gelenken und Raycasts;
Culling pro Objekt (von selbst, auch für die Schatten), Teile (`obj.Parent`), gröbere Modelle in der Ferne (`obj.AddLod`, `model.Simplified`), Mipmaps (`texture.Mipmaps`; auf DOS und ESP32
nur auf Wunsch) und Picking (`cam.Pick`). Gemessen (dos16, ein Programm mit Szene, Physik und schlankem Renderer):
366 KB geladen, ohne Physik 321 KB.

### 16.1 Offen

**Größe und Speicher:**

* **640x480 auf dos16:** der Paletten-Framebuffer (300 KB) passt mit dem Programm nicht in den konventionellen Speicher. Wege: eine Kamera, die ihre Bänder direkt in den
  Videospeicher schreibt (VESA 101h mit Bänken), oder der Framebuffer in XMS/EMS.
* **XMS/EMS auf dos16:** Ablage für Meshes und Texturen, pro Objekt eingeblendet.
* **Texturen mit Palette** (8 Bit je Texel); auf dos16 RGBA-Texturen nach dem Umrechnen verwerfen.
* **Festkomma** im schlanken Renderer auch zwischen den Ecken, Zeilen und 16-Pixel-Stücken (`float` ist auf einem 8086 ohne FPU teuer).
* **Weniger Code im vollen Renderer:** Schatten, Bumpmapping, Billboards, Threads, Vulkan nur, wenn ein Programm sie benutzt.
* Weiter kürzen: `Camera.Render`, `Scene.Add`, die Konstruktoren, die Physik auf dos16 (~52 KB).
* `defined`-Handles und -Eigenschaften lohnen erst, wenn die Natives C-Zahlen nehmen (`__S3DGetF(int, int)`).

**Fehlende Bausteine für Spiele:**

* Eine **Raumstruktur** über dem Culling pro Objekt, das jedes Objekt der Szene einzeln prüft (Räume mit Portalen für Level; ein Gitter für offene Gelände: ganze Zellen fallen weg).
* Teile (`obj.Parent`) an einem Teil eines Modells (die Waffe in der Hand der Animation), Kameras und Lichter als Teile, Physik für Teile (ein Körper aus mehreren Formen).
* LOD für Modelle mit Teilen (`.f3d`) und mit einem Billboard als letzter Stufe; Mipmaps auch für Bump-Maps.
* Schatten im schlanken Renderer: weiche Kante (2x2 gemittelt) und Punktlichter; heute nur das erste Richtungslicht, harte Kante.

**Terrains:** in Stücke teilen (z. B. 32x32), die ohne Sicht wegfallen, LOD je Stück; Farben nach Höhe, mehrere Texturen nach Höhe/Neigung; `HeightAt` bei geneigtem Terrain und
die Neigung des Bodens (`NormalAt`).

**Modelle:** Texturen in der Datei, Überblenden zwischen Clips, Ereignisse am Ende eines Clips; Skins (Knochen) bewusst nicht.

**Effekte:** Partikel im GPU-Renderer mit Tiefe (heute Partikel und Tönung über dem GPU-Bild), Partikel mit Textur, Emitter-Richtung im Raum des Objekts, die übrigen
Materialeffekte (Farbrotation der Palette, Flackern, Wellen, Toon), später evtl. eine fire-Funktion als Vertex-Shader.

**Physik:** Gelenke an anderen Punkten als der Mitte, Scharniere, Drehung für Kapseln, Rollwiderstand.

**Zu prüfen:** der Generator erzeugte für `sync`/`try` ein `switch` über `int64_t` (`EndFinally`), das Watcom auf 16 Bit ablehnt (E1078).

## 17. Mess-Werkzeug für Größe, Speicher und Typisierung

Gebaut: `forge build ... --engine native --stats` (Text und JSON), `forge stats vorher nachher`, der Heap zur Laufzeit mit `FIRE_STATS=1` ([forge](tools/forge.md)).

**Offen:** der Heap-Bericht auf Abruf aus dem Programm und mit der Linkage `static`; ein Test, der Grenzen hält (z. B. „Scene3D Physics“ passt auf dos16 in den Speicher).

## 18. Volle Qualifikation mit dem Importnamen

Gebaut ([projects.md](tools/projects.md) "Names of libraries"). **Offen:** eine Bibliothek, die für sich selbst gebaut wird (ihre eigenen Tests), sieht ihre Namen nur kurz (`Parser`,
nicht `LibA.Parser`); Vervollständigung und Hover im Editor zeigen die vollen Namen nicht eigens an.

## 19. Arrays mit jedem Typ

Gebaut, auch mit `defined`, `defined` für einzelne Werte, Lambdas mit Signatur und Typparameter ([SPEC 8.4.2 und 8.10b](spec/SPEC.md), [Arrays und Listen](language/07-arrays-and-lists.md)).
Selektoren (`lambda member<T> xs[]`) bleiben ohne Elementtyp: ein Selektor ist je nach Art ein anderes Reflection-Objekt.

## 20. `defined` für Felder herleiten: Basisklassen

Gebaut ([SPEC 8.10b](spec/SPEC.md), [TYPES](spec/TYPES.md)), auch für Klassen mit Basisklasse; mit JSON oder Reflection nur für Klassen mit `[InferDefined]`.

## 21. Typisierte Spezialisierungen generischer Methoden

Gebaut ([SPEC 5.8.1](spec/SPEC.md)): `List<int>`/`List<float>`, `Dictionary<int, int>`/`<int, float>`, Arrays in Variablen. Gemessen (nativ, Release): `List<int>.Add` 61 -> 15 ns,
`Dictionary<int, int>` mit 200 000 Einträgen setzen 355 -> 150 ns, lesen 95-140 -> 56 ns.

**Offen:**

* `l[i]` näher an den 3 ns einer Klasse mit `defined int items[]`: das Ergebnis ist ein `Value` (ein Element kann undefined sein), dazu die Prüfungen „lebt die Liste“ und „lebt das
  Array“ je Zugriff (77 Instruktionen je Durchlauf).
* `Find` prüft je Kettenglied jedes seiner Arrays; `Resize` nach einem Entfernen verdichtet Eintrag für Eintrag (kein Blockkopieren möglich).
* Die einmal geprüften Arrays in Variablen auch für Arrays aus Feldern von `self` und für Parameter (ihr Typ ist dem Generator oft unbekannt: ein Vergleich mit einem unbekannten
  Wert könnte einen Operator aufrufen).

## 22. Öffentliche Member in PascalCase, paketweise

Umgesetzt für Prelude, Packages, Werkzeuge und Beispiele (Entscheidung des Benutzers: eine Konvention, der Compiler setzt sie nicht durch). Bewusst klein: die Namen, die ein Benutzer in
`Name="..."` eines `.fxml` schreibt, die erzeugten Mitglieder `window` und `dataContext`, die Felder der Entitäten in `docs/data`. Was von außen per Name erreicht wird (JSON-Schlüssel,
fxml-Attribute, Reflection, Spalten), wird nicht stillschweigend umbenannt.

Hinweise für ein Umbenennen mit `forge serve` `rename` (scope `path`):

* Aufrufer über `var`/`any` und bloße Namen in einem Lambda `on x => ...` findet der Server nicht. Danach alle Projekte samt Tests übersetzen und `TC008` abarbeiten; Zugriffe auf `any`,
  Programme in Zeichenketten und `Reflect.*` brauchen eine Suche und Läufe.
* Er prüft nur die eigene Klasse: ein neuer Name, den ein Vorfahre schon hat (`Top`, `Length`, `Cursor`), verdeckt ihn still. Er benennt auch gleichnamige Konstruktor-Parameter um.
* Ein Feld, das wie eine Klasse heißt (`Font`, `Model`, `Scene`), nicht mit dem Server umbenennen und nicht großschreiben, wenn es die Klasse im Besitzer verdeckt.
* Ein Feld kann keine Interface-Property erfüllen (`E4065`); Feld und Methode oder Property gleichen Namens schließen sich aus.

## 23. Reflection: lange Namen, JSON-Tabellen

Gebaut: Namen jeder Länge.

* **Später, vielleicht (Entscheidung des Benutzers):** jede Klasse bekommt eine JSON-Feldtabelle, weil `Serialize` jedes Objekt nimmt und ein JSON-Slot ohne deklarierte Klasse jede Klasse
  erreicht. Eine Einschränkung wäre eine Änderung der Semantik und käme, wenn überhaupt, als **global** einstellbare Option, nicht als Annotation je Klasse.
* **Entschieden, nicht machen:** `rf_call` nicht auf Namen beschränken, die als Literal im Programm stehen (fxml-Handler bilden Namen zur Laufzeit); die Attribut- und Parameterlisten von
  `RfMember` nicht weglassen.

## 24. Prüfung über Modulgrenzen (E6003)

Gebaut ([errors.md](tools/errors.md) "The link check"): fehlende Mitglieder und falsche Argumentzahlen zwischen Programm, Bibliotheken und Paketen. Nicht geprüft: `any`, `Reflect.*`, JSON,
Markup-Bindungen, Zugriffsrechte über Module (`TC012` wird dort nicht gemeldet), die Typen von Überladungen (nur Name und Zahl der Argumente).

## 25. Geschlossene Arrays: Offenes

`new T[n]` ist überall ein geschlossenes, getyptes Array, ein Array behält seinen Elementtyp, ein statisch bekannt falscher Wert ist ein Fehler, auch lax ([DECISIONS](DECISIONS.md), SPEC 3.1 und
8.4.2). Offen:

* Bereichsgrenzen, `TC006` (Einheit) und Typargumente generischer Methoden sind lax weiter Warnungen (Empfehlung: dieselbe Regel, wenn der Besitzer es will; der Fallout ist nicht gemessen).

## 26. Private Methoden über Modulgrenzen: nativ wie die VM

Gebaut: der Verteiler eines Moduls prüft den Zugriff auf eine private Methode eines anderen Moduls wie die VM (`AccessDeniedException`).

**Offen - eine andere Ausnahme nativ:** ruft Modul B dynamisch (`any`) eine private Methode auf einem Objekt einer Klasse von Modul A auf (keine Unterklasse, die B bedient), geht der Aufruf über die
Tabellen von A. Mit `--linkage static` lassen diese eine private Methode weg, die A selbst nie mit Namen aufruft: nativ kommt `MissingMemberException`, die VM wirft `AccessDeniedException`. Beheben
hieße, für eine weggelassene private Methode eine Zeile zu behalten, die nur `accessDenied` wirft. Aufgenommen auf Wunsch des Besitzers (14.12.2026).

## 27. Id-Tabellen der Framebuffer, Renderer und Fonts poolen (ganz hinten)

Entscheidung des Besitzers (Dezember 2026): vorerst **kein Pool**, die Folgen sind gemessen und dokumentiert ([Graphics](graphics/README.md#what-stays-of-a-framebuffer-or-a-renderer-that-is-destroyed-one-slot), [UI: Ownership und Lecks](ui/README.md#families-checked-for-growth)).

* **Stand:** Brushes und Pens geben den Slot einer zerstörten Instanz wieder her (`FireGfxIdPool`). Die Tabellen der **Framebuffer**, **Renderer** und **Fonts** vergeben jede Id nur einmal: übrig bleibt je
  zerstörter Instanz ein Zeiger (8 Byte auf 64-Bit), je geöffnetem Popup, Menü (1 Framebuffer + 1 Renderer) und Dialogfenster (2 Framebuffer), nie je Frame. Gemessen: 12 bis 16 Byte je Dialog, 16 Byte
  je Menü; 1 MB nach etwa 65.000 Menüs.
* **Zu tun:** dieselbe Technik für die drei Tabellen (`fire_gfxb_pushPooled`/`fire_gfxb_unpush`, Ids mit Generationszähler). Alle Stellen, die die Ids als reine Indizes lesen, müssen auf
  `fire_gfxb_slotOf`: `fire_bridge_graphics.h` (`fire_gfxb_fbOf`, `fire_gfxb_rendererOf`, `FbDestroy`, `RndCreate`, `RndDestroy`, Slicer, die Presenter-Hooks `attach`/`detach`),
  `native/abi/fire_gfx_host.h` (ein Fenster zeigt einen Framebuffer über seine Nummer; `fire_gfx_host_reset`), `fire_bridge_scene3d.h` (DirectDrawing), die Windows-Bridge (`fire_display_c.h`) und die
  Rückgabe an die VM-Seite; ein Fenster, das eine Nummer hält, darf nach dem Zerstören nicht den nächsten Framebuffer in dem Slot zeigen. Danach `libforge.c` neu erzeugen (`--check`).
* **Wann:** wenn ein Programm Monate ohne Neustart läuft und laufend Oberflächen öffnet (Kiosk, Dauerläufer).

## 28. Kurze Syntax für „Besitz übernehmen und behalten“ (absehbar)

Entscheidung des Besitzers (17.12.2026): wo ein Setter, eine Methode oder ein Konstruktor ein Objekt-Argument in ein eigenes Feld oder eine eigene Liste legt und es als eigenes behandelt, steht oft die lange
Form `try x.TakeTo(this)` gefolgt von `this.field = x` oder `this.list.Add(x)`. Das wird **in absehbarer Zeit auf die kurze Syntax umgestellt**: `this.field = try take x` bzw. `this.list.Add(try take x)` (übernimmt,
was dem Aufruf gehört, und lässt eine Variable des Aufrufers beim Aufrufer).

* **Stand:** `try take` im Setter geht in VM und nativ gleich ([Ownership](language/13-ownership.md)). Umgestellt sind der Lexer des Code-Editors, `ItemsSource`/`SetItems`, `SetDataContext` und die
  scene3d-Setter. Die lange Form steht noch an rund 140 Stellen in `packages/` (`grep -rn 'TakeTo(this)' packages`): u. a. compression, io, http, linq, circuits, json, ui, ui.docking, ui.code, usb.
* **Zu tun:** diese Stellen mechanisch auf die kurze Form bringen (jeweils mit den vorhandenen Tests absichern), danach den Hinweis auf die lange Form in der Doku streichen.

## 29. Aufwecken der Wartenden beim Ende eines Threads (noch zu evaluieren)

In beiden Engines gleich: jeder endende Thread weckt **alle** Threads, die auf irgendein Thread-Ende warten (`join`, Warteschlange `g_pendingExc`, `mainFinish`/`vmThreadsEnd`). Das ist die einfachste korrekte
Lösung, kostet bei n gleichzeitig wartenden Threads aber n Weckrufe je endendem Thread, zusammen etwa **O(n²)**; bei Hunderten schlafender Threads wäre ein Test auf 45 bis 90 s gekommen.

* **Entscheidung des Besitzers (17.12.2026):** nicht jetzt ändern, **als noch zu evaluieren** festhalten. Im normalen Betrieb (bis wenige Dutzend Threads) fällt es nicht auf; gemessen bis 2.000 lebende
  Threads, ein Lauf mit 16.000 steht aus.
* **Zu evaluieren:** (1) Messung bei 200, 1.000 und 5.000 wartenden Threads (VM und nativ): Zeit des Endes aller Threads, CPU-Last durch Weckrufe; (2) ob gezieltes Wecken (je Thread eine Bedingung oder ein
  Warteobjekt) die Zeit senkt und wie groß der Eingriff in die Thread-Verwaltung (`fire_rt.h`, `vm_threads.c`) wäre; (3) ob das Risiko (verlorene Weckrufe, Deadlocks beim Programmende, `terminate`) den Nutzen aufwiegt.

## 30. `resume` nach einem Fehler der Laufzeit überspringt die ganze Anweisung (beschlossen)

Entscheidung des Besitzers vom 28.12.2026, die Regel je Anweisung steht in [DECISIONS](DECISIONS.md). Kommt nach dem Release; heute setzt die gescheiterte Operation `undefined` oder den Standardwert ein, und die Anweisung läuft weiter.

* **Zu tun:** Compiler (die Tabelle `ResumeAt`: eine Stelle je Anweisung statt je Operation), VM, `gen/resumed.c`, SPEC 7.5, [BYTECODE](spec/BYTECODE.md) und die Testfälle zu `resume`, die mit `undefined` weiterrechnen.
* **Noch festzulegen beim Einbau:** `do`/`while`, `for`, `foreach`, `switch` und ein Lambda mit nur einem Ausdruck, nach derselben Regel.
* **Dazu, ohne Änderung der Sprache:** hinter dem direkten Aufruf einer fire-Funktion und dem Ende eines Blocks prüfen, wo die Stelle entfallen kann (`resume` macht schon in der gerufenen Funktion weiter; in `platform` rund 23 % der Stellen).
* **Gemessen** (`platform` für Windows, eine Datei, gcc `-O2`): ohne 10.371 der 11.215 Stellen 128 s statt 148 s und 5,3 MB statt 6,1 MB Code; mehr als etwa 10 % Bauzeit ist also nicht zu erwarten.
