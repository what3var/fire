# Die Breite von Arrays je Programm (`#arraywidth`)

**Stand 27.12.2026: alle neun Schritte aus Abschnitt 9 sind gebaut; der letzte (Längen in 64 Bit) steht in 9.1.** Grundlage ist die [Entscheidung](../DECISIONS.md#länge-von-arrays-über-dem-int-des-programms-einheiten-im-markup-27122026) des Besitzers: Ein Array, das länger ist als das `int` des
Programms, ist verboten; je Programm lässt sich festlegen, wie breit Arrays sind (Native, 32, 64); was nicht passt, ist möglichst schon beim Übersetzen ein Fehler. Dazu der Grundsatz: Nichts wird still abgeschnitten.
Die Regeln der Sprache stehen in [SPEC 8.2.3](SPEC.md#823-width-of-arrays-arraywidth), die Anleitung in [Arrays](../language/07-arrays-and-lists.md#long-arrays-in-a-program-with-a-narrow-int). Diese Seite sagt, warum es so ist und wie es gebaut ist.

## 1. In Kürze

```fire outline
#intwidth 16
#arraywidth 32          // native (ohne Angabe), 32 oder 64

byte screen[] = new byte[64000]
int[32] n = screen.length       // .length ist hier ein int[32]
int m = screen.length!int       // OverflowException, wenn es nicht passt
int k = screen.length           // TC001 im eigenen Code; in einem Package zur Laufzeit geprüft
```

* **Ohne Angabe gilt `native`**: Ein Array hat höchstens so viele Elemente, wie das `int` des Programms zählt (16 Bit: 32767). Mehr ist ein Fehler beim Übersetzen oder die `OutOfMemoryException`.
* **Mit `32` oder `64`** hat `.length` den breiten Typ. Die Regeln für breite Zahlen (SPEC 8.2.2) gelten dann, wie sie sind.
* **Packages** müssen nichts casten: Kommt eine zu breite Zahl in ein einfaches `int`, wird sie zur Laufzeit *geprüft* statt wie vorher geschnitten. Das schließt zugleich eine Lücke, die mit Arrays nichts zu tun hat (2.3).
* In Programmen mit 64-Bit-`int` ist der erzeugte Code derselbe wie ohne die Einstellung.
* **Wo eine Länge 64 Bit hat** (jedes gewöhnliche Programm, sonst mit `64`), geht ein Array auf einem 64-Bit-System bis 2^48-1 Elemente, also so weit wie der Speicher (9.1).

## 2. Wie es davor war

Dieser Abschnitt beschreibt den Stand vor dem Umbau (`07e1a04d`; Zeilennummern von damals).

### 2.1 Speicher und Grenzen

Die Länge liegt überall in einem `uint32_t`; angelegt werden höchstens 2147483647 Elemente, **auch in 64-Bit-Programmen**. Kein Programm konnte also mehr als 2^31-1 Elemente haben, und ein 32-Bit-Programm hat
das Problem gar nicht (`new byte[n]` mit `n = 3000000000` wirft dort schon richtig). Betroffen sind nur Programme mit `#intwidth 16`. Das ist nicht jedes DOS-Programm: Ohne Angabe hat `int` auch auf `dos16` 64 Bit.

| Was | Wo (`native/runtime/fire_rt.h`) | Grenze | Typ in der Sprache |
|---|---|---|---|
| Array, getyptes Array | `Arr` 1923, `newArray` 12431, `newTypedArray` 11537, `newJagged` 12761 | 2^31-1 | `.length`, `Count`: `int` (`typechecker3.c:543`) |
| `byte[]`, `word[]` | `Buf` 1956, `newBuffer` 12732, `newWordBuffer` 11528; `bufSize` rechnet in 32 Bit (1968) | 2^31-1 | `int` |
| String | `Str` 1721, `allocStrOr` 4911 | 2^31-1 Zeichen | `int` |
| `.length` lesen | `lengthOf` 12260 und die direkten Wege in `vm_run.c` und `gen/cppgenerator7.c` | | `Int(length)`: **schneidet** auf das `int` des Programms |
| Index | Vergleich in 64 Bit gegen die Länge (z. B. 12246) | keine eigene | jede Breite; `a[39999!int[64]]` geht schon |
| `new T[n]` | der Wert in 64 Bit | negativ: `ArgumentException`, zu groß: `OutOfMemoryException` | jede Breite |
| `foreach` | `ForeachBegin` (`vm_run.c:4487`) nimmt die geschnittene Länge | **bricht ab 32768** | |
| `List`, `Dictionary`, `HashSet` | `defined int count` (`native/tables/prelude.fire:960`, 1228), Grenze durch das Wachsen | siehe 2.2 | `int` |
| `StringBuilder` | ein `byte[]`, 2 Bytes je Zeichen (`FIRE_SB_APPEND`, 6675) | siehe 2.2 | `int` |
| Streams, Dateien | Position und Größe `int[64]`; `offset`, `count` von `Read`/`Write` `int` (`packages/io/io.fire:78`) | ein Aufruf: das `int` | |
| Natives, Inline-C | `FireBytes.length`, `name_length`: `uint32_t` | 2^32-1 | |
| Array-Literal | die Anzahl im Bytecode ist ein `u16` (`compiler2.c:939`) | 65535, siehe 2.2 | |

**dos16** hat das Huge-Modell: Ein Block ab 16 KB kommt mit `halloc` direkt von DOS und darf größer als 64 KB sein (`cc/fire_cc_watcom.h:105-133`), höchstens 256 solche Blöcke zugleich. Die Grenze ist der freie
DOS-Speicher (unter 640 KB). `tests/retro/dos16-big` legt `new byte[100000]` und `new int[30000]` an, mit 64-Bit-`int`. Ohne Huge-Modell ist ein Block kleiner als 64 KB (`blockSize`, 4325); mehr ist die `OutOfMemoryException`.
Je Element: `byte` 1, `int` 4 (mit `#intwidth 16` oder `32`), `any` 16 Bytes. Mit 32767 Elementen sind also 32 KB `byte[]` erreichbar, aber 128 KB `int[]`.

### 2.2 Was ein 16-Bit-Programm tat

VM und nativ gleich, wo nichts anderes steht; `n` ist `int[64] n = 40000`.

| Programm | Ergebnis |
|---|---|
| `new byte[n].length` | `-25536`; `a.length < 100` ist wahr |
| `byte a[70000!int[64]]`, `a.length` | `4464` |
| Literal mit 40000 Elementen, `.length` | `-25536` |
| `for (int i = 0; i < a.length; i++)` | läuft nie |
| `foreach (x in a)` | VM: `MissingMemberException: 'MoveNext'`; nativ: `Array index -32768 out of range` |
| `a.Select(...).Sum()`, `a.ToList().Count` (linq) | `0`, `0` |
| `a.Fill(7)` | `Buffer index -25536 out of range` |
| `IO.File.WriteAllBytes(p, a)` | `offset/count (0/-25536) are outside of the buffer` |
| `Json.Serialize(a)` (`int[]`) | ein Text von 200001 Zeichen, `.Length` ist 3393 |
| `s + s` mit 20480 Zeichen, `.Length` | `-24576` |
| `List<int>`, 40000 mal `Add` | `Invalid array size -26310`: Die Liste will von etwa 26000 auf 39226 wachsen, obwohl 32767 gingen |
| `Dictionary`, ab etwa 16384 Einträgen | `__array_copy: the count is outside the arrays` |
| **`StringBuilder`, 10000 mal `Append("x")`** | **`Length` ist 8188: der Rest geht still verloren** (die neue Puffergröße 32768 wird zu -32768) |

Dazu kommt ein Fehler ohne `#intwidth`: Ein **Array-Literal** mit 54000 Elementen geht; mit 60000 bekommt die VM falsche Elemente, ab 65536 stürzt sie ab (SIGSEGV), nativ verschwinden Elemente.

### 2.3 Die eigentliche Lücke: `int` schneidet, was über `any` oder ein Package kommt

Der Checker verlangt für `int m = breit` einen Cast (`TC001`). Zur Laufzeit wird aber geschnitten (`intProgram`, `fire_rt.h:5978`, und die gleiche Stelle in `vm_run.c:167`), und der Checker sieht nicht alles:

* **`any`**: `any x = n; int m = x` gibt nur die Warnung und dann `-25536`. Dasselbe bei einem Feld, einer Property, einem Parameter, einem Rückgabewert, einem Element und `List<int>.Add(x)`.
* **Packages**: Fehler in ihrem Code meldet forge einem Programm nicht (`fcTypeCheckRun` beginnt bei `firstUserSource`), und ihr eigener Build prüft mit 64 Bit. Mit 16 Bit geprüft haben die 62 Packages **53** solche
  Stellen, mit 32 Bit **47** (am meisten `data.mysql` 16, `ui.host` 7, `http` 6, `tls` 5). Sie schnitten still.

Das widersprach dem Grundsatz, unabhängig von Arrays. Seitdem prüfen alle diese Stellen (`IntNative`, `intProgram`), auch in Programmen ohne `#arraywidth`.

## 3. Wer mehr als 32767 Elemente braucht

Kein Beispiel im Repository und kein Package setzt `#intwidth 16`; das tun nur Tests. Diese Packages legen in einem solchen Programm leicht mehr an:

| Package | Was | Vorher |
|---|---|---|
| `audio` | ein Ton von 1 s mit 44100 Hz: 88200 Bytes | `Audio.Bytes.Size` (`audio.fire:61`) rechnet 65536 dazu, wenn die Länge negativ ist. Das stimmt nur bis 65535: **bei 100000 Bytes ist `Sound.Length` still 34464** |
| `scene3d` | `new byte[w * h * 4]` (`scene3d.fire:661`, 666, 708, 715): 320x200 sind 256000 | `w * h` läuft schon vorher über |
| `graphics` | Der Bildspeicher liegt im nativen Teil, kein fire-Array | geht |
| `filesystem` | `ReadAllBytes`, `WriteAllBytes`, `ReadAllText` | `ReadAllBytes` liest 40000 Bytes richtig, `WriteAllBytes` wirft |
| `compression`, `tracker`, `hash` | arbeiten in Stücken von 16 KB; `Deflate.Compress(byte[])` und fertige WAV-Puffer sind groß | je nach Länge |
| `xms` | ein Block von 200 KB; `Size` ist `kb * 1024` als `int` (`xms.fire:66`) | `Size` und die Prüfung in `Move` laufen über |
| `data.sqlserver` | `new byte[65535]` (`sqlserver.fire:582`) | `Invalid byte buffer size -1` |

Mehr als 2^31 Elemente in einem Programm mit 32-Bit-`int` braucht nichts im Repository; große Dateien gehen über Streams mit `int[64]`.

**Mit `#arraywidth 32`** rechnen diese Packages mit `int[64]` und nehmen lange Puffer: `IO.Stream` und seine Ableitungen, `filesystem`, `compression`, `hash`, `net`, `tls`, `process`, `http`, `audio`, `xms`, `dos`, `x86`, `machine`, `graphics`,
`scene3d`. `Audio.Bytes.Size` rechnet nichts mehr dazu. **Ohne** kommt aus dem Package die `OutOfMemoryException` mit dem Hinweis auf `#arraywidth 32` (`tests/cases/native/6885` und `6886`). `xms`, `dos`, `x86` und `machine` sind nur übersetzt, nicht auf DOS ausprobiert.

* `Read(buffer, offset, count)` eines Streams gibt weiter ein `int` zurück: Ein Aufruf liefert bei 16 Bit höchstens 32767 Bytes (weniger als verlangt darf er immer). `Write` gibt ein `int[64]` zurück und schreibt alles.
* Ein eigener Stream, der `Read` oder `Write` mit `int offset, int count` überschreibt, geht weiter; was nicht passt, ist dort die `OverflowException`.
* `usb` nimmt weiter `int`: Größere Blöcke sind die `OverflowException`.

## 4. Die Einstellung

| Ort | Form |
|---|---|
| Quelltext | `#arraywidth native`, `#arraywidth 32`, `#arraywidth 64` |
| `.fireproj` | `"arrayWidth": "native"`, `32` oder `64` neben `intWidth`; in spark ein Feld in denselben Projektoptionen |
| Ziel in `fire.native.json` | `"arrayWidth"` neben `intWidth` |
| Befehlszeile | `--array-width native`, `32` oder `64` |

Der Vorrang ist der von `intWidth`: Befehlszeile, Projekt, Direktive, Ziel. Es zählt die Einstellung des Programms, nicht die einer Bibliothek.

**Die Breite `W` einer Länge ist die größere von `int` und Einstellung.** `native` ist also `int`, und die Einstellung macht nie etwas schmaler.

| `int` | `native` | `32` | `64` |
|---|---|---|---|
| 16 | `int`, bis 32767 | `int[32]`, bis 2^31-1 | `int[64]`, bis 2^48-1 |
| 32 | `int`, bis 2^31-1 | dasselbe | `int[64]`, bis 2^48-1 |
| 64 | `int`, bis 2^48-1 | dasselbe | dasselbe |

Die 2^48-1 (281474976710655) gelten auf 64-Bit-Systemen. Auf einem 32- oder 16-Bit-System bleibt es bei 2^31-1: Mehr passt dort nicht in den Speicher, und die Längen behalten ihre 32 Bit.

## 5. Die Typen, drei Wege im Vergleich

| | (a) `.length` ist breit, überall Cast-Pflicht | (b) `.length` bleibt `int` und wirft | **(c) `.length` ist breit; eigener Code castet, sonst prüft die Laufzeit** |
|---|---|---|---|
| Still falsch | nein im eigenen Code, **ja in Packages** (2.3) | nein | nein |
| Beim Übersetzen gesehen | ja | nein | im eigenen Code ja |
| Packages ändern | **122** weitere Stellen, nur für Arrays; **202** mit Strings | 0 für die Richtigkeit | 0 für die Richtigkeit |
| `i < a.length` bei 64000 Elementen | geht | wirft, obwohl nur verglichen wird: Jede Schleife bräuchte `LongLength` | geht |
| Zweiter Name für die Länge | nein | ja | nein |
| Neue Regel | keine | eine | keine im Checker; `int` prüft statt zu schneiden |

Die 122 sind gemessen, nicht geschätzt: `.length` von Arrays bekam im Checker eines Versuchs-forge den Typ `int[32]` (eine Zeile, `typechecker3.c:543`), dann wurden alle 62 Packages mit 16-Bit-`int` geprüft: 175 statt 53
Fehler (89 `TC002`, 25 `TC001`, 8 `TC003`; `data.sqlserver` 27, `http` 20, `data.mysql` 15, `usb` 8, `compression` 6). Mit `int` 32 und `int[64]` sind es genauso viele (169 statt 47). Einige Packages hatten in diesem Aufbau noch
andere Fehler, die Zahl kann also etwas zu klein sein. Sie ist trotzdem klein gegen die Menge der Lesestellen (3413 mal `length`, `Length` und `Count` in Packages), weil die meisten nur vergleichen, indizieren oder `var` benutzen.

**Gebaut ist (c).** Im Einzelnen, wenn `W` breiter ist als `int`:

| Ausdruck | Typ und Verhalten |
|---|---|
| `a.length`, `a.Length`, `a.Count`, `s.Length` | `int[W]`. Der Wert trägt seine Breite immer, nicht nur wenn die Zahl groß ist: `a.length * 2` rechnet auch über `any` immer in `W` |
| `var n = a.length` | `int[W]`: 183 solche Zeilen in Packages (alle Arten von Längen) stimmen von selbst |
| `int n = a.length` | eigener Code: `TC001`, wie für jede breite Zahl. Package oder über `any`: `OverflowException`, wenn es nicht passt |
| `a[i]`, `new T[n]` | jede Breite, ohne Cast, wie heute |
| `for (int i = 0; i < a.length; i++)` | Der Vergleich ist breit. Ist das Array zu lang, wirft `i++` bei 32767 die `OverflowException`. Also richtig oder laut, nie still. Im eigenen Code zusätzlich die Warnung `TC072`: `i` endet bei 32767, nimm `int[32] i` |
| `for (...; i = i + 1)` | `+` läuft wie immer um: `a[-32768]` ist die `IndexOutOfBoundsException`; ein Rumpf ohne `a[i]` liefe endlos. Die Warnung gilt auch hier |
| `foreach (x in a)` | zählt innen immer breit |
| `list.Count`, `dict.Count`, `IReadOnlyList.Count` | `int` (siehe unten); ein Array über die Schnittstelle: geprüft |

Schleifen der Form `for (...; i < x.length; ...)` gibt es in Packages und Prelude 199, mit `.Length` 24, mit `.Count` 774 (die letzten bleiben ganz unberührt).

**Strings: dieselbe Breite.** Text und Puffer werden ständig ineinander verwandelt (`ToBytes`, `StringBuilder`, `Split`, Dateien). Mit zwei Breiten wirft das eine, was das andere erlaubt. Die Grenze sitzt an einer Stelle (`allocStrOr`).

**`List`, `Dictionary`, `HashSet`, `StringBuilder.Length`: bleiben `int`.** Ihr Zähler ist ein erklärtes `int` im Prelude und Teil der Schnittstellen. Sie fassen höchstens 32767 Elemente und werfen dann eine klare
`OutOfMemoryException`. Wer mehr braucht, nimmt ein Array. Der Puffer eines `StringBuilder` hat zwei Bytes je Zeichen und ist kein Array des Programms: `__SbCall` 6 legt ihn an, deshalb gehen auch ohne `#arraywidth` 32767 Zeichen.

**Im Prelude** steht `int[wide]`: `int[64]` in einem Programm mit schmalem `int`, sonst `int`. So bleibt der Bytecode eines 64-Bit-Programms gleich. Breit sind damit auch `Index` und `Length` der `IndexOutOfBoundsException` und die Angaben
über den Speicher in `Environment`. Ein Enumerator zählt breit; `foreach`, linq und `GetEnumerator` erreichen jedes Element.

**Package-Autoren** schreiben `var n = a.length` oder für Stellen in großen Daten `int[64]`, wie `audio` und `filesystem` es tun.

## 6. Unverträgliche Teile

Der Speicher eines Arrays ist bei jeder Breite derselbe. Eine andere Breite ist darum nie ein Absturz, aber ein anderer Typ von `.length`: Sie wird abgelehnt.

| Was | Wie |
|---|---|
| Bibliotheken als Quelle (der Normalfall) | werden mit dem Programm übersetzt, die Einstellung des Programms gilt |
| Statische und geteilte Bibliotheken | Der Kopf jeder C-Datei trägt die Schalter (`cppgenerator2.c:740`). Ein `#define FIRE_ARRAY_WIDE 32` daneben ändert den Schlüssel; der Cache baut sie passend |
| Native Plugins | Der Hash über Kopf und Schalter (`gen/plugins.c:17`) passt nicht: `LibraryException` beim Laden, ohne neuen Code |
| **`.fireplugin` in der VM** | die Breiten von `int`, `float`, `word` und von Arrays müssen dieselben sein, sonst `LibraryException` mit beiden Angaben |
| Bytecode (`.fbc`) | Bit 6 der Flags, Feature-Stufe 20 und ein Byte, nur wenn `W` breiter ist als `int` ([BYTECODE](BYTECODE.md)). Eine ältere VM lehnt die Datei ab, alle anderen Dateien bleiben gleich |
| VM-Varianten | **keine neuen.** `fire-i16` und `fire-i32` lesen Grenze und Breite aus dem Programm (`g_arrayWide`). Die VM für 64-Bit-`int` enthält davon nichts |
| Native Teile von Packages für die VM | Version 2 der Schnittstelle (`length` eines `fire_val` hat 64 Bit); eine ältere Bibliothek wird abgelehnt und aus den Quellen neu gebaut |

## 7. Kosten

Ein Programm mit Schleifen über Arrays und Puffer, 20000 kleinen Puffern, einer `List`, einem `StringBuilder` und Feldern (linux-x64): Millionen Befehle (callgrind), vor und nach dem Umbau. Nativ mit gcc `-O2`, die VM mit `-O1`.

| | `int` 64 | `int` 32 | `int` 16, `native` | `int` 16, `#arraywidth 32` |
|---|---|---|---|---|
| nativ | 125,5 → 125,5 | 336,3 → 304,9 | 500,2 → 502,2 | 592,5 |
| VM | 2232 → 2232 | 2337 → 2208 | 2342 → 2287 | 2285 |
| Größe des Programms (ohne Symbole) | 198920 → 198920 | 211208 → 211208 | 264456 → 264456 | 268552 |
| Größe der VM (ohne Symbole) | 1112800 → 1112800 | 1120992 → 1120992 | 1120992 → 1125088 | dieselbe |

Der Aufschlag mit `#arraywidth 32` kommt von der Marke der Breite, die jede Länge trägt, und vom Vergleich zweier Breiten. Ein Array, ein Puffer und ein String brauchen kein Byte mehr. Der Bytecode eines 64-Bit-Programms ist Byte für Byte derselbe.
Auf `dos16` und auf einem ESP32 wurde nicht gemessen; auf dem ESP32 hat `int` ohne Angabe 64 Bit, dort kostet es nichts.

**Schritt 9** (Längen in 64 Bit), dasselbe gemessen mit einem ähnlichen Programm (nativ gcc, Modus Performance; VM `-O1`), vorher und nachher:

| | `int` 64 | `int` 32 | `int` 16 |
|---|---|---|---|
| nativ | 94,2 → 92,2 | 103,4 → 102,3 | 240,7 → 237,5 |
| VM | 1736 → 1734 | | |
| Größe des Programms (ohne Symbole) | 297264 → 301360 | 313648 → 325936 | 342320 → 342320 |

`tests/bench`: `array` 18,3 → 18,3, `list` 6,3 → 6,1, `string` 23,9 → 23,9 Millionen Befehle; `print("hello")` 47288 → 47288 Bytes; die VM 1116896 → 1116896. Ein Array, ein Puffer und ein String brauchen kein Byte mehr.

## 8. Fehler

**Beim Übersetzen**, wo der Wert bekannt ist (`TC071`, die Warnung `TC072`):

| Was | Meldung |
|---|---|
| `new byte[100000]`, `byte a[100000]`, jede Dimension von `new T[a][b]`, auch über Konstanten und in `static`-Feldern | Fehler: `An array of 100000 elements is longer than this program allows (32767: int has 16 bits) - write '#arraywidth 32'.` |
| dieselben über 2147483647, wo Längen 32 Bit haben | derselbe Fehler mit `#arraywidth 64` |
| dieselben über 281474976710655, bei jeder Breite | Fehler, ohne den Hinweis |
| Array-Literal oder String-Literal, das zu lang ist | derselbe Fehler mit der Anzahl |
| `new Resource("f").Bytes()`, `.Text()` direkt auf einer Datei über der Grenze | Fehler; `new Resource("f")` allein bleibt erlaubt (ein Bild liest der native Teil). Sonst zur Laufzeit |
| `int n = a.length` bei breitem `.length` | `TC001`, `TC002`, `TC003` wie heute |
| `for (int i ...; i < a.length; ...)` bei breitem `.length` | Warnung `TC072` |

**Zur Laufzeit:**

| Was | Exception |
|---|---|
| Größe über der Grenze: `new T[n]`, `copy`, `s + s`, `PadLeft`, ein Puffer aus einem Native | `OutOfMemoryException`: `An array of 40000 elements is larger than one can be (at most 32767; '#arraywidth 32' allows longer ones).` |
| `List`, `Dictionary`, `HashSet`, `StringBuilder` am Ende | dieselbe, mit ihrem Namen |
| eine breite Zahl in ein einfaches `int` | `OverflowException` mit Wert und Bereich, wie bei `x!int` |

Natives legen Puffer mit `allocBuf` an (das keinen Fehler melden kann). Die Prüfung sitzt darum in `allocArrOr` und `allocBufOr`, nicht nur in `newArray` und den anderen: Sonst käme aus einem Package doch ein zu langes Array.

`forge serve` (der Editor) prüft mit den Breiten des Builds, auch `#intwidth` ([FORGE_SERVE](FORGE_SERVE.md)): `TC071` für 32767 und `TC072` stehen schon beim Tippen da.

## 9. Schritte

| | Schritt | Aufwand |
|---|---|---|
| 1 | Fehler, die nicht warten müssen: `StringBuilder` verliert Text; `List` und `Dictionary` wachsen bis an die Grenze; Breiten beim Laden eines `.fireplugin` vergleichen; Array-Literal ab 65536 (geht jetzt; falsch wurde es, sobald der Funktion die 65536 Konstanten ausgingen); `foreach` über ein Array zählt innen breit, ein Enumerator wirft hinter 32767 eine `OverflowException` | M |
| 2 | Breite Zahl in ein einfaches `int`: prüfen statt schneiden (Felder, Parameter, Rückgaben, Elemente, Typargumente; VM und Generator) | M |
| 3 | Grenze beim Anlegen von Arrays, Puffern, Strings; die Meldung. Ab hier gilt `native` | S |
| 4 | Die Einstellung: Direktive, Projekt, Ziel, Befehlszeile, `plan --json`, spark (Texte in allen Sprachen) | M |
| 5 | Typ und Wert von `.length`; `foreach` zählt breit; Warnung für `for` | M |
| 6 | Fehler beim Übersetzen für bekannte Größen, Literale, Ressourcen | S |
| 7 | Bytecode-Stufe, VM, Schalter im Kopf der C-Dateien | S |
| 8 | Packages, die mit `32` mehr können sollen: `Read`/`Write` der Streams, `filesystem`, `compression`, `audio`, `hash`, `scene3d`, `xms`. SPEC 8.2.2, Sprachseiten, Fehlerliste | M |
| 9 | Längen in 64 Bit speichern (9.1) | L |

Alle Schritte sind gebaut.

### 9.1 Längen in 64 Bit

* **`FireLen`** (`fire_rt.h`) ist der Typ jeder Länge, jeder Anzahl und jedes Index im Speicher: `uint64_t` auf einem 64-Bit-System, sonst `uint32_t`. Mit `FIRE_LEN_MAX` fragt die Laufzeit, wie lang ein Array sein darf;
  `FIRE_LEN_LONG` ist 2^48-1. So kann keine Rechnung mit einer Länge überlaufen: 2^48 mal 16 Bytes je Element sind 2^52. `blockSize` rechnet die Größe eines Blocks in `size_t` und ergibt `SIZE_MAX`, wenn sie nicht
  hineinpasst; dann schlägt das Anlegen fehl.
* **Kein Kopf ist größer geworden** (Array 56 Bytes, String 24, Puffer 48): Byte-Reihenfolge und Elementart eines Puffers stehen jetzt in seinen Flags.
* **Natives**: `FireBytes.length` und `name_length` sind `FireLen`; die Schnittstelle der Packages für die VM hat Version 2 ([natives](../packages/natives.md)).
* **Aufrufe des Systems**, die weniger zählen (`send`, `WriteFile`, zlib, SQLite), bekommen die Daten in Blöcken, oder der Aufruf wirft: ein Datagramm über 65535 Bytes, ein Text oder Blob über 2147483647 Bytes in SQLite, eine Zeile Text
  über 2147483647 Zeichen in `graphics`. Nichts wird gekürzt.
* **`List`, `Dictionary`, `HashSet`, `StringBuilder`** zählen mit `int`, in einem gewöhnlichen Programm also in 64 Bit, und gehen mit. Bei 32-Bit-`int` enden `List` und `StringBuilder` bei 2147483647, `Dictionary` und `HashSet` bei
  1073741824 Einträgen, mit der `OutOfMemoryException`.
* **Der Debugger** zeigt mehr als 1000 Elemente in Teilen ([Protokoll](NATIVE_DEBUG_PROTOCOL.md#werte-v)).
* Ein Array-**Literal** hat höchstens 2147483647 Elemente; so viele kann keine Quelldatei nennen.

## 10. Testfälle

`tests/cases/native/6880` bis `6886` (dazu `6735`, `6842`, `6863`, `6865`), `tests/cases/types/6890` bis `6892`, `tests/linkage/array-width`, `tests/retro/dos16-big`. Für Längen über 2^31: `native/6888` bis `6890` (`6888` und `6889` legen je 2 GB an und berühren davon nur wenige Seiten; sie laufen nur, wo
der Speicher frei ist, und nie zugleich) und `tests/linkage/debug-long-array`. VM und nativ gleich:

* Grenze: 32767 geht, 32768 wirft (`any`, `int`, `int[64]`, `byte`, `word`, mehrere Dimensionen, `copy`, Literal, String, `PadLeft`, ein Puffer aus einem Native).
* Konstante Größe zu groß: `new`, Deklaration, Konstante, `static`, zweite Dimension, Literal; bei `#arraywidth 32` ohne Fehler; 300000000000000 bei jeder Breite ein Fehler.
* `#arraywidth 32` mit 70000 Elementen: `.length`, `.Count`, `var`, `a.length * 2`, dasselbe über `any`, Index am Ende, `for` mit `int[32]`, `for` mit `int` (Warnung, `OverflowException`), `foreach` über Array, Puffer, String und in linq.
* `any` in ein `int`: Variable, Feld, Property, Parameter, Rückgabe, Element, `List<int>.Add`, jeweils die `OverflowException`; `$int` schneidet weiter.
* `List`, `Dictionary`, `HashSet`, `StringBuilder` bis genau an die Grenze und einen weiter.
* Packages mit `#arraywidth 32`: 100000 Bytes schreiben und lesen, `Sound.Length`, `Compress`, `Json`.
* Verschiedene Breiten: Plugin (nativ, VM), geteilte Bibliothek, `.fbc` mit einer älteren Stufe; Vorrang der vier Orte.

## 11. Fragen an den Besitzer (alle nach der Empfehlung entschieden, 27.12.2026)

**1. Eigener Code castet, Packages werden zur Laufzeit geprüft?** *Empfehlung: ja (Weg c).* Mit `#arraywidth 32`:

```fire outline
int n = a.length            // eigener Code: Fehler beim Übersetzen
int n = a.length!int        // so, oder: int[32] n, var n
Http.Send(a)                // im Package steht `int n = a.length`: geht bis 32767, sonst OverflowException
```

**2. Eine zu breite Zahl, die über `any` in ein `int` kommt: Exception statt Abschneiden, in jedem Programm mit schmalem `int`?** *Empfehlung: ja; es folgt aus „stilles Schneiden ist nie OK“.*

```fire outline
#intwidth 16
int[64] big = 40000
any x = big
int m = x                   // heute still -25536, dann OverflowException; x$int schneidet weiter
```

**3. Gilt `native` ohne Angabe auch auf dos16?** *Empfehlung: ja, überall.* Wer einen Bildschirm von 64000 Bytes als Array will, bekommt die Zeile vom Compiler genannt.

```fire outline
#intwidth 16
var screen = new byte[320!int[32] * 200]    // Fehler: ... write '#arraywidth 32'
```

**4. Haben Strings dieselbe Breite wie Arrays?** *Empfehlung: ja.*

```fire outline
#arraywidth 32
int[32] n = text.Length     // wie text.ToBytes().length
```

**5. Bleiben `List` und `Dictionary` beim `int`?** *Empfehlung: ja; mehr als 32767 Elemente nur in Arrays.*

```fire outline
int n = list.Count          // bleibt ohne Cast, auch mit #arraywidth 32
list.Add(x)                 // beim 32768. Element: OutOfMemoryException
```

**6. Ist eine konstante Größe über 2147483647 auch in 64-Bit-Programmen ein Fehler beim Übersetzen?** *Empfehlung: ja.* Heute ist es eine Exception, und die Seite über [Ausnahmen](../language/14-exceptions.md#running-out-of-memory-or-stack) fängt sie im Beispiel; das Beispiel nähme dann eine Variable.

```fire outline
var big = new int[3000000000]       // heute OutOfMemoryException, dann Fehler beim Übersetzen
```

**7. Reicht bei `64` vorerst der Typ `int[64]`, mit höchstens 2147483647 Elementen wie in jedem 64-Bit-Programm heute?** *Empfehlung: ja, Schritt 9 erst, wenn ein Programm es braucht.* Der Besitzer wollte Schritt 9 danach doch; er ist gebaut (9.1), die Fragen 6 und 7 gelten seitdem mit 281474976710655 statt 2147483647.

```fire outline
#intwidth 32
#arraywidth 64
int[64] n = a.length        // der Typ ist breit
var b = new byte[size]      // size über 2147483647: weiter die OutOfMemoryException
```
