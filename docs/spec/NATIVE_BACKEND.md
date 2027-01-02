# Der native Build: fire wird C

`forge build --engine native` macht aus einem Programm eine eigenständige ausführbare Datei: der Generator übersetzt den Bytecode in C, ein C-Compiler übersetzt dieses C zusammen mit der Laufzeit `native/runtime/fire_rt.h`.
Dieses Dokument beschreibt den Generator (`native/forge/gen`), was er von der Laufzeit verlangt, die Ziele, das Bauen (`native/forge/build`) und die getrennte Übersetzung. Wie forge im Ganzen aufgebaut ist, steht in [FORGE_C.md](FORGE_C.md).

## Warum C

* **Der Optimierer des C-Compilers arbeitet mit.** `var i = 0` ist `Int(0)`; die Art des Werts steht beim Übersetzen fest, und der allgemeine Weg (Art prüfen, Einheit prüfen, rechnen) faltet sich zu nacktem Code zusammen.
* **Kein Programmformat, kein Lader, kein Dispatch.** Auf einem ESP32 liegt das Programm als normaler Code im Flash.
* **C gibt es überall**: Desktop, Mikrocontroller, DOS, 16-Bit-Windows, WebAssembly. Es ist auch die Grenze, an der getrennt übersetzte Bibliotheken zusammenkommen.

```
fire-Quellen -> Lexer -> Parser -> Resolver -> Typprüfer -> Compiler -> Bytecode -> Linker
                                                                                     |
                                                            +------------------------+-----------------+
                                                            v                                          v
                                                     .fbc für die VM                       Generator (native/forge/gen)
                                                                                                       |
                                                                     fire_program.c (C11) + fire_rt.h  [+ fire_natives.cpp]
                                                                                                       |
                                                                                 gcc, clang, MSVC, tcc, Open Watcom, emcc, ESP-IDF
```

* **`fire_program.c`** ist das Programm in C11; mit `"split"` sind es mehrere Dateien ([NATIVE_SPLIT.md](NATIVE_SPLIT.md)).
* **`fire_rt.h`** ist die Laufzeit in einem Header. Ihr globaler Zustand liegt in der Einheit, die `FIRE_RT_IMPLEMENTATION` definiert.
* **`fire_natives.cpp`** gibt es nur, wenn ein Package Natives in C++ hat. Es sieht dieselbe Laufzeit als C++ (`fire_rt_cpp.hpp`); das Programm ruft jeden Native über eine C-Funktion `fire_nat_N`. Der C-Compiler gehört dann zum C++-Compiler der
  Toolchain (`g++` -> `gcc`, `em++` -> `emcc`).
* **JSON**: die Engine `fire_json.h` und dahinter die Tabellen der Klassen des Programms ([JSON](../stdlib/json.md)).

**Der Generator lehnt ab, was er nicht kann**, mit dem Grund; er übersetzt nie mit anderer Bedeutung.

## Wie der Code übersetzt wird

* **Der Operandenstapel verschwindet.** Seine Tiefe ist an jeder Instruktion bekannt; Platz `k` ist die C-Variable `sk`.
* **Scopes verschwinden**, solange sie nur Werte halten: eine lokale Variable ist eine C-Variable (`B<scope>_<slot>`, Parameter `P<slot>`, Globale `G<slot>`).
* **Sprünge werden `goto`**, jede Funktion eine C-Funktion.
* **Klassen**: eine Nummer und ein Layout der Felder, die der Basisklasse zuerst. Hat das Feld in jeder Klasse denselben Platz, ist der Zugriff ein fester Index; sonst gehen die Helfer `gf_<feld>`/`sf_<feld>` nach der Klasse.
* **Methodenaufrufe** gehen über eine erzeugte Weiche je Name und Zahl der Argumente: alle Klassen sind bekannt. Gibt es nur eine Implementierung, ruft der Code sie direkt, und der C-Compiler bettet sie ein.
* **Überladungen**: wo erst die Werte entscheiden, bewertet eine erzeugte Funktion die Argumente nach denselben Punkten wie VM und Typprüfer (`FIRE_OV_*`).
* **Runden**: der Generator beginnt bei `<main>` und nimmt dazu, was der erzeugte Code braucht. Was er dabei über Typen lernt, kann früheren Code ändern; er wiederholt das, bis sich nichts mehr ändert. Danach schreibt er jede Tabelle (Strings, Einheiten, Typargumente, Arrays, Enums, …) einmal. Ein Eintrag, der erst danach verlangt wird, ist ein interner Fehler mit Namen und Tabelle (`fgTableWritten`, `fgNewEntry`): er gehört in die Runden.
* **Klassen-Deskriptoren** (`FireClassDesc`, `kClassDescs`): was die Laufzeit über eine Klasse wissen muss - Name, Destruktoren, `ToString`, welche `catch`-Typen sie ist - ist eine Zeile einer Tabelle, kein `switch`. So kann jedes Modul seine Klassen selbst beschreiben.
* **Lambdas** sind gezählte Werte: Funktionszeiger, kopierte Captures, Ziel von `on`. Ein Aufruf aus fire auf ein zerstörtes Ziel wirft die `DestroyedException`; einen Rückruf der Laufzeit (Probe, Native) überspringt sie still.
* **`extern`** ist ein direkter Aufruf der C-Funktion. Ein Zeiger auf eine Variable bekommt eine Kopie, die danach zurückgeschrieben wird.

<a id="regeln-für-die-runtime-gelernt"></a>

### Regeln für die Laufzeit

* **Funktionen nehmen `Value` als Wert**, nicht als Adresse. Die Adresse einer Variablen, die an einen nicht eingebetteten Aufruf geht, hält sie im Speicher statt im Register - und weil die Stackplätze wiederverwendet werden, alle. Das kostete Faktor 5 bis 10.
* **Die billige Prüfung steht beim Aufrufer**, die Arbeit in einer eigenen Funktion (`retainP`, `claimToListP`, `aget_g`): eine Zahl hat nichts zu zählen und nichts zu besitzen, und der Aufruf kostet mehr als die Frage.
* Kein `longjmp`, keine C++-Ausnahmen: sie fehlen auf manchen Zielen.

## Speicher: Besitz, Handles, Zähler

Die Regeln der Sprache stehen in [SPEC.md](SPEC.md) Abschnitt 2. So setzt der erzeugte Code sie um:

* **Objekte, Arrays und Puffer haben genau einen Besitzer.** Jeder Scope, der etwas besitzen kann, hat eine Liste (`OwnList`); `new` hängt das Neue in die des innersten Scopes, `feld = new X()` in die des Objekts. Beim Verlassen werden die Listen von innen nach außen zerstört, in der
  Reihenfolge der Erzeugung: zuerst die Destruktoren, dann die eigenen Objekte. Scopes ohne Objekte kosten nichts.
* **Der Speicher wird am Ende des Stapels frei** (`batchBegin`, `g_zombies`): alle Destruktoren eines Scopes sehen seine Objekte noch.
* **Handles.** Ein Wert trägt neben der Adresse einen Platz in einer Tabelle und eine Generation. Beim Zerstören bekommt der Platz eine neue; jeder Zugriff vergleicht (`leafAlive`: ein Laden, ein Vergleich) und meldet sonst die `DestroyedException`, bevor freigegebener Speicher berührt wird. In Performance
  (`FIRE_UNCHECKED`) gibt es weder Tabelle noch Prüfung.
* **`return` nimmt den Baum mit** (`transferTree`): gehört der Wert einem Scope, der endet, wandert er zum Aufrufer - und mit ihm alles Erreichbare, das diesen Scopes gehört, zu dem Objekt, das darauf zeigt.
* **Argumente**: was ein Aufruf mitbekommt (`f(g())`, `f(take x)`), reist in der Argumentliste `AL` des Aufrufers und stirbt nach dem Aufruf, wenn der Aufgerufene es nicht behielt. Damit er seine Liste erkennt (`try x.Take...`, `try take`, `try delete`), setzt der Aufrufer `g_argIn` direkt vor dem Aufruf.
* **Zuweisung nach außen** (`hoistFrom`), `TakeLocal`/`TakeUpwards`/`TakeGlobal`/`TakeTo`, `take x`, `delete x` sind kleine Funktionen der Laufzeit; `try take x` und `try delete x` fragen vorher, ob der laufende Aufruf der Besitzer ist (`tryTakeOwned`, `tryDeleteValue`).
* **Strings und Lambdas werden gezählt.** Speicherorte halten einen Zähler; frische Werte liegen im temporären Pool und sterben mit ihrem Scope; Konstanten zählen nie. Liegt ein Wert ohne Zähler unter den Operanden eines Aufrufs, der seinen Ort ersetzen könnte, hält ihn der Pool so lange (`holdTemp`).
  Wo ein Platz sicher keine Referenz ist, entsteht kein Zählcode.
* **Der Speicher kleiner Objekte**: ein Objekt bis 256 Bytes kommt aus einem Pool (`FIRE_OBJ_POOL`), der leere Blöcke erst zurückgibt, wenn der Speicher ausgeht (`objPoolTrim`); das spart malloc seine Verwaltung (ein Punkt aus zwei `int`: 64 statt 80 Bytes).
  Mit Threads hat jeder fire-Thread darin einen eigenen Teil ohne Sperre. Ein Objekt darf in einem anderen Thread sterben als dem, der es angelegt hat: es bleibt dann dort, und was ein Thread zu viel hat, geht in Stapeln von 64 an die anderen; endet er, gibt er alles ab.
  Mit dem AddressSanitizer, auf kleinen Zielen und mit GIL bleibt es bei malloc.
* **Was erst beim Gebrauch Speicher wird**: Puffer kommen mit `calloc`, ihre Seiten zählen erst, wenn etwas darin steht. Eine `List` wächst um die Hälfte.

Abweichung von der VM: Buchstabenklassen und Groß-/Kleinschreibung gehen nur für Latein, Griechisch und Kyrillisch.

## Werte, Felder und Arrays

### Breite von `int`

Ein `Value` hat auf jedem Ziel 16 Bytes: 8 für Art, Breite, Einheit und Handle, 8 für die Nutzlast. Bei `#intwidth 32` oder `16` schneidet jede Rechnung auf die Breite des Programms (`FIRE_INT_CUT`); ein Wert aus einer breiteren Deklaration (`int[64]`) behält seine und rechnet darin. Welche Typen es gibt, steht
in [TYPES.md](TYPES.md).

### Schmale Felder

Ein Feld vom Typ `int` (bei 32 oder 16 Bit), `float` (bei 32 Bit) oder `bool` braucht 8 Bytes; zwei davon teilen sich einen Platz (`nvGet`/`nvSet`). Nicht mit Threads, in Debug-Builds, Modulen und Plugins, und nicht, wenn die Adresse des Felds genommen wird. Hat eine andere Klasse ein Feld desselben Namens mit einem breiteren `int` (`int[64] index`), bleibt nur deren Feld groß.

### Gepackte Objekte

Ein Feld, das in jeder Klasse `defined` ist und eine feste Art und Einheit hat, ist eine C-Zahl hinter den Plätzen des Objekts (`objRaw`, `gen/packed.c`). Wer Felder liest, ohne die Klasse zu kennen (JSON, Reflection, Debugger), geht über `FirePlace`. In Modulen entscheidet allein die Deklaration, denn ein Modul kennt nicht alle
abgeleiteten Klassen. Die Adresse eines solchen Felds ist ein Zeiger eigener Art (`K_PtrObj`): Schreiben über ihn prüft wie eine Zuweisung. 300 000 Objekte mit drei `defined int` und einem `defined bool` brauchen 35 statt 45 MB.

### Der Objektkopf

Was die meisten Objekte nie brauchen - ihre Besitzliste, Typargumente, der Trace einer Ausnahme -, liegt in einem Block `ObjExt`, den die Laufzeit erst anlegt, wenn er gebraucht wird. Der Kopf hat damit 48 Bytes (64 Bit) oder 32 (16 und 32 Bit).

### Typisierte Arrays

Ein Array mit Elementtyp hält eine C-Zahl je Element statt eines `Value` (`ArrTyped`); `new int[n]` ist von Anfang an so. `undefined` ist ein selten benutzter Wert des Typs; nur wenn er als echte Zahl gespeichert wird, merkt sich eine Maske das. Arrays von Klassen, Interfaces, `string` und Enums bleiben Values, prüfen aber jedes Element (`g_arrClasses`). Wer die
Werte braucht (ein Native, `ref a[i]`), packt das Array einmal aus; der Typ gilt weiter. Ein Feld, das als typisiertes Array deklariert ist, setzt jeder Weg typisiert - auch JSON und Reflection. `List<int>` und `Dictionary` halten ihre Zahlen deshalb roh.

### Skalare

Wo der Generator die Art eines Werts kennt, lebt er als C-Zahl im **Schatten** seines Platzes (`s0_n` ein Int, `s0_f` ein Float, `s0_b` ein Bool, `s0_w` ein Wort); seine Einheit steht im Typ. Rechnungen, Vergleiche, Sprünge, Elemente typisierter Arrays, `Math`-Funktionen und Zugriffe auf Felder arbeiten direkt darauf. Jede andere Benutzung
macht vorher einen `Value` daraus; an einem Sprungziel ist nie ein Platz skalar. Eine lokale Variable, in die nur solche Zahlen kommen, ist selbst eine C-Zahl. Nicht in Debug-Builds (der Debugger liest Values) und nicht mit `#intwidth 16`.

Woher der Generator die Art kennt: aus Konstanten und Rechnungen, aus `defined`, aus Prüfungen (`GuardTop`), aus dem Typ eines Felds, das überall gleich deklariert ist, und aus den Typargumenten einer `List<T>`, die die Funktion selbst anlegt.
Wo das alles nichts sagt, nimmt er den Typ, den die Typprüfung für den Ausdruck bewiesen hat ([Typen der Prüfung im erzeugten Code](TYPED_CODEGEN.md#was-gebaut-ist-paket-b)): Zahlen ohne Einheit in der Breite des Programms, `bool`, `word`, `string`, `char`, Enum, Klasse, jeweils mit oder ohne
`defined`. Nicht für Arrays, nicht in einer getrennt gebauten Library und nicht in einem Programm mit `resume`.

Eine Prüfung fragt darum nur, was noch offen ist. Hinter ihr hat der Wert den geprüften Typ, bis die Variable neu gesetzt wird: ein Parameter `Token t` ist geprüft, `t.text == what` danach nur noch ein Vergleich zweier Texte (`strEq`),
`a.next == b` einer zweier Referenzen, wenn keine Klasse, die dort sein kann, ein `operator==` hat oder frozen ist. Ob ein Objekt noch lebt, fragt jeder Zugriff weiter.
`FIRE_TYPE_ASSERT=1` schreibt für die Tests jeden dieser Typen als Prüfung in das C.

### Felder als C-Typen

Ein `defined`-Feld mit fester Einheit hat Art und Einheit seines Platzes ab dem Initialisierer. Danach liest und schreibt ein direkter Zugriff nur die Zahl. Ein Objekt mit Probes nimmt den langen Weg: jeder Schreibzugriff, den eine Probe erreichen kann, fragt zuerst das Objekt.

### Parameter und Rückgaben als C-Typen

Eine Methode mit `defined int`-, `defined float`- oder `defined word`-Parametern oder einer `defined`-Rückgabe bekommt einen C-Rumpf `fN_c` mit diesen Typen (`gen/cabi.c`). Ein direkter Aufruf geht dorthin; was die Zahl nicht beweist, prüft die Aufrufstelle. `fN` bleibt die Hülle mit Values für Weichen, Interfaces, Lambdas und Reflection.
Nicht für generische Methoden, Setter, Konstruktoren, Methoden mit `try` und Debug-Builds. `trust x` prüft einmal an Ort und Stelle, dahinter entfällt die Prüfung.

**Über die Grenze eines Moduls** (`--linkage static/shared/plugin`) führt ein dritter Eingang: `fx_<Modul>_<Klasse>__<Name>_x`. Er hat dieselben C-Typen und ruft den C-Rumpf, der `static` bleibt. Beide Seiten bestimmen seine Signatur allein aus dem Bytecode der Methode (`CAbiParams`, `ExportedReturn`), nie aus dem, was der Generator über den Rumpf herausfindet. Deshalb steht sie im Hash der Schnittstelle (`CExportText` in `AbiHash`): ändert sich eine Prüfung, ist es eine andere Bibliothek.

* Eine Zahl kommt nur zurück, wenn jedes `return` dieselbe `defined`-Art mit derselben festen Einheit prüft. Sonst gibt der Eingang einen Value.
* Private Methoden haben keinen, außer ihren Fassungen für Typargumente (`Add<int>`): die ruft, wer die allgemeine Methode ruft.
* Wo mehrere Klassen die Methode haben können, gehen die Zahlen durch einen Verteiler (nächster Abschnitt).

**Private Felder in einer Bibliothek** haben ihren deklarierten Typ. Bei `protected` und `public` weiß die Bibliothek nicht, was der Code einer abgeleiteten Klasse über eine Adresse speichert. Private Felder erreicht sonst nur `class extends` aus einem anderen Modul, und dort prüft jeder Weg: die Zuweisung, `ref` (nur eine Variable genau dieses Typs) und ein Zeiger aus `unsafe` (er schreibt durch den Setter; Fall `linkage/numbers-across-modules`).

### Zahlen durch einen Verteiler

Über ein Interface oder bei einer überschriebenen Methode steht erst zur Laufzeit fest, welche gemeint ist. Der Verteiler `call_…` nimmt und gibt Values. Hat der Aufruf einfache Zahlen dabei, steht davor eine kleine Funktion `n_…` (`NumberCall` in `gen/cppgenerator.c`):

* Sie nimmt die Zahlen als `FireInt`, `Real` oder `bool`, fragt nach der Klassennummer und ruft den C-Rumpf `fN_c` der Klasse oder deren Kopie für Zahlen. Geben alle Ziele dieselbe Art Zahl, gibt auch sie eine C-Zahl.
* Alles andere (Klasse eines anderen Moduls, Ziel ohne C-Rumpf, zerstörtes Objekt, `undefined`, ein Thread an einem Objekt des Hauptprogramms) geht über `n_…_away` in den Verteiler wie bisher. Die Funktion steht getrennt, damit der C-Compiler den kurzen Teil in den Aufrufer einsetzt.
* Das gilt in einem Stück, in Modulen und in Bibliotheken (dort für die eigenen Klassen). Fälle 6985 und `linkage/numbers-across-modules`.
* Gehört das Objekt zu einer Klasse eines anderen Moduls, sucht `fireMissed` die Methode über ihren Namen und merkt sich je Thread die letzten 64 Treffer (Klasse, Name, Zahl der Argumente). Was ein Plugin an eine Klasse anhängt, wird nicht gemerkt.

### Kopien für Zahlen

Wird eine Methode ohne `defined` oder ein Lambda mit einfachen Zahlen aufgerufen, bekommt sie eine Kopie `fN_c`, deren Parameter an diesen Stellen C-Zahlen sind (`NumberCopy` in `gen/cppgenerator.c`). Das gilt auch, wenn die Methode wegen anderer Parameter schon einen C-Rumpf hat (Fall 6986). In der Kopie steht das Ergebnis von `value is of int` fest, der andere Zweig wird nicht erzeugt, und die Zahl hat keinen Besitzer. Gibt jedes `return` eine Zahl derselben Art, ist auch die Rückgabe eine C-Zahl.

* Ein Parameter vom Typ `T` einer Klasse: die Aufrufstelle fragt, ob die Liste kein Typargument hat (`List<any>`), sonst geht der Aufruf in die allgemeine Funktion, die prüft.
* Grenzen: 3 Kopien je Funktion, 200 je Programm (oder Modul), 700 Bytes Bytecode. Nicht für Debug-Builds, `--optimize size` und Funktionen mit `try`.
* In einem Modul (`--linkage static/shared/plugin`) bekommen nur seine eigenen Funktionen eine Kopie, und nur dieses Modul ruft sie: sie ist `static` und steht nicht in seiner Schnittstelle. Wo eine Methode später überschrieben werden kann (Bibliothek, Plugin, `shared`), kommt ihre Kopie über den Verteiler für Zahlen dran.
* Eine kleine Kopie mit einer oder zwei Aufrufstellen steht als `FIRE_ALWAYS_INLINE` in ihrem Aufrufer. Eine Kopie, die eine andere aufruft und selbst von einer gerufen wird, nie (sonst könnten sich zwei gegenseitig enthalten).
* Lambdas: der Generator merkt sich je Variable, Parameter und Feld, aus welchem Literal das Lambda wahrscheinlich kommt (`lamGuesses`). `xCallKnownLambda` prüft mit `lamIs`, ob es dieses ist, lebt, an kein Objekt gebunden ist und in diesem Thread zu Hause ist, und ruft dann die Kopie. Sonst läuft der gewöhnliche Aufruf. Steht das Literal fest (`KindLam`), ist das Ergebnis auf beiden Wegen eine Zahl.
* `v = v + w` (auch `-`) mit zwei einfachen ints schreibt nur die Zahl von `v` (`xIntInPlace`).

Messwerte: [BENCHMARKS](../BENCHMARKS.md) Teil 8.

### `[RawAdd]`

Eine Methode mit `[RawAdd]` ([SPEC](SPEC.md) 8.5) beginnt mit dem Opcode `RawAdd`. `RawAddEntry` (`gen/cppgenerator4.c`) setzt an den Kopf ihrer Funktion, vor Stack-Wächter und Frame, den Versuch der Laufzeit: Objekt lebt, Array lebt, hinter der Anzahl ist Platz, der Wert passt unverändert - dann speichern, zählen, zurück. Sonst läuft die Funktion wie ohne Attribut. Weil der Versuch in der Funktion steht, gelten Überschreibungen, Interfaces, `any` und Methodenreferenzen von selbst, auch über die Grenzen von Libraries und Plugins.

* Was passt, entscheidet `rawAddTyped` der Laufzeit nach Elementtyp, Einheit und Typargument, für ein Array ohne Elementtyp `rawAddUntyped`. Bei jedem Zweifel ist die Antwort nein. Beide Engines benutzen dieselbe Funktion.
* In den Kopien für Zahlen und in `Add<int>`, `Add<float>` ist die Art des Werts bekannt: dort stehen `rawAddInt`, `rawAddReal` und `rawAddPlain` an Ort und Stelle.
* Ein Thread an einem Objekt der Globals nimmt immer den Rumpf, ebenso ein Objekt mit einem beobachteten Feld (`probe`).
* **Am Aufruf** steht der Versuch zusätzlich, wo der Generator die Methode ohnehin direkt ruft und das Argument sicher eine Zahl ist (`RawAddHere`; `rawAddIntTo`, `rawAddRealTo`, `rawAddPlainTo`). Welche Fassung gemeint ist, sagt das statische Typargument des Empfängers, sonst die Kopie für `any`. Gelingt der Versuch nicht, folgt der Aufruf wie bisher. Kommt die Liste aus einem anderen Modul (`List` aus `core`), gibt es dort keine Kopie für `any`: der Aufruf prüft dann selbst, ob die Liste kein Typargument hat (`RawAddThere`). Die Anzahl liegt in Modulen gepackt hinter den Feldern (`half` = -2 in `rawAddPlace`).
* Eine Liste, die die Funktion selbst mit `new List<...>()` angelegt hat und die in ihrem Platz bleibt (`ExactObjType`), hat bekannte Typargumente. Dort entfällt die Prüfung, und nur die passende Fassung wird gerufen.

### `l[i]` und `l.Count` einer Liste

`return this.items[index]` ist alles, was der Operator tut. Ist der Index ein einfacher int und wird der Operator direkt gerufen, liest `ListElementHere` (`gen/cppgenerator8.c`) das Element deshalb an der Aufrufstelle: `rawIntAt`, `rawRealAt` und `rawValueAt` geben die Adresse des Elements oder NULL. Bei NULL (Index außerhalb, `undefined`, Einheit, Liste der Globals in einem Thread) läuft der Aufruf, der auch die Ausnahme wirft. Ein Getter, der nur ein Zahlenfeld zurückgibt (`Count`), wird als Feld gelesen (`GetterField`).

### Arrays ohne Strings und Lambdas (`F_PLAIN`)

Ein neues Array trägt das Bit `F_PLAIN` in `Owned.flags`: kein Element ist oder war ein String oder Lambda. Solche Arrays kopiert (`valuesMove`) und löscht (`leafFree`) die Laufzeit, ohne die Elemente anzusehen, und `[RawAdd]` speichert, ohne den alten Wert zu lesen. Das Bit gilt für beide Engines.

* Wer einen String oder ein Lambda speichert, nimmt das Bit weg (`FIRE_ARR_RETAIN`, `FIRE_ARR_COUNTED`). Es kommt nie zurück.
* `arrItems` nimmt es auch weg, weil niemand weiß, was über die Adresse geschrieben wird: Natives, JSON, Debugger, `ref`. Wer nur liest, nimmt `arrValues`.
* Ein Array der Globals verliert es, bevor ein Thread es sieht (`markArrayShared`).
* Ohne das Bit ist nichts falsch, nur langsamer. Ein Plugin, das das Bit nicht kennt, würde es stehen lassen; deshalb ist `FIRE_PLUGIN_FORMAT` seit damals 9.

### Kopien von Values

Ein `Value` zu kopieren kostet auf einem 8086 rund 14 Bytes Code je Stelle. Der Generator liest eine Variable deshalb direkt statt über eine Kopie im Stackplatz (Alias-Plätze), und Funktionen der Laufzeit, die nur lesen, gibt es auch mit Adresse (`...P`). Auf den Zielen von Open Watcom nehmen fire-Funktionen ihre Values per Adresse (`fN_p`, `PointerCalls`).

## Ausnahmen

`throw` sucht einen Handler in der Kette `g_handlers`, die in den Frames der Funktionen mit `try` liegt.

* **Der passende `catch`** läuft auf dem Stack der Wurfstelle, als eigene C-Funktion `C_<funktion>_<n>`. So kann `e.resume()` dort weitermachen. Die Variablen, die ein `catch`-Block benutzt, liegen in einem Struct (`FR_<funktion>`), alle anderen bleiben gewöhnliche C-Variablen.
* **Abgerollt** wird über ein Merkmal (`g_unwind`): nach jedem Aufruf, der werfen kann, prüft der Code es (`FIRE_UW(U..)`), verlässt seine Scopes und kehrt zurück, bis zur Landestelle der Funktion mit dem `try`. Ein Programm ohne `throw`, `try` und Destruktoren hat diese Prüfungen nicht.
* **`finally`** ist ein Block mit zwei Plätzen für den Grund, aus dem er betreten wurde. Verlässt er sich selbst mit `throw` oder `return`, stirbt die verdrängte Ausnahme mit dem Scope des Blocks (`finallyHold`).
* **Wem die Ausnahme gehört** (SPEC 7.6): unterwegs niemandem (`excTravel`); im `catch` dem Scope des Blocks (`excCatch`). Dieser Scope endet erst nach denen der Wurfstelle.
* **Eine unbehandelte Ausnahme** des Hauptprogramms wird gemeldet; danach rollt das Programm ab, mit Destruktoren und `finally`, und endet mit Exitcode 1 (`fire_failEnd`). Wirft dabei noch ein Destruktor, geht die Ausnahme verloren (ein Debug-Build meldet sie). Ein Absturz rollt nichts ab.
* **Ein `try` ohne passenden `catch`** wird übersprungen (`throwValueR`): der passende `catch` weiter außen läuft auch dann auf der Wurfstelle, abgerollt wird erst danach, an den übersprungenen Landestellen vorbei. Hat das
  übersprungene `try` ein `finally`, läuft das zuerst: abgerollt wird bis dorthin, und `EndFinally` wirft von da aus weiter. Fängt niemand die Ausnahme, wird Schritt für Schritt abgerollt und dann gemeldet.
* **`resume`** geht nur an die Wurfstelle selbst. Lief auf dem Weg ein `finally` (auch das am Ende eines `sync`-Abschnitts), ist sie abgerollt: `resume` wirft eine `ResumeException`, `e.CanResume` ist `false`. Nach einem
  `resume` sind alle Handler um die Wurfstelle wieder angemeldet, auch die übersprungenen, und ein `await ... until` hat seine Grenze wieder (`fire_untilOver`). Das gilt in der VM genauso.
* **Hinter einer fortgesetzten Operation** steht am Ende der Funktion ein Stück Code (`U<n>`, `gen/resumed.c`): es geht hinter der ganzen Anweisung weiter (eines je Anweisung und Abräumcode: `StubSkip`), legt an einem `throw` als Ausdruck die Konstante der Stelle ab, oder wirft noch einmal. Für den Fluss der Typen ist das Ende der Anweisung ein weiteres Ziel jeder Operation in ihr (`SkipEdge`): was sie dazwischen gelernt hat, gilt dahinter nicht. Aus den Prüfungen eines Setters kehrt die Funktion mit gesetztem `UW_RESUMED` zurück: die Zuweisung am Aufruf ist gescheitert ([BYTECODE](BYTECODE.md#die-stellen-für-resume)).
  Es steht nur in Programmen, die `resume` oder `CanResume` an etwas benutzen, das eine Ausnahme sein kann (`any`, `Exception`, ein Interface, das eine Ausnahme implementiert; nicht an einer eigenen Klasse, die diese Namen hat: `SettleResumes`), und in allem, was mit `--linkage shared` oder als Plugin gebaut wird: dort setzt vielleicht fremder Code fort. Eine statische Library gibt es darum in zwei Fassungen, mit und ohne.
* **Ein `catch`, den ein `resume` innerhalb seines eigenen `try` verlässt**, bekommt keine Landung: das Programm geht am fortgesetzten `throw` weiter. Die Laufzeit merkt sich solche Handler
  (`finallyOnly == 2`) und ruft, bevor der Wurf weitergeht, ihre `C_…` noch einmal mit `FIRE_CATCH_LEFT` auf: der Zweig räumt nur den Scope des `catch` ab. Er steht nur in Programmen, die
  `resume` aufrufen, und wo das nicht bekannt ist (`--linkage shared`, Plugin).

<a id="der-stack-wächter---stack-guard"></a>

### Der Stack-Wächter, Abstürze, Stack-Traces

Jede fire-Funktion außer `<main>` prüft am Eintritt den Stapelzeiger; `--stack-guard on|off|auto` schaltet das (`auto`: aus in Performance). Das, der Frame für Stack-Traces und der Absturzbericht eines Programms mit Fenster stehen in [STACKTRACE.md](STACKTRACE.md), Abschnitte 13 bis 15.

## Zeilen des Programms im C (`#line`)

Vor dem Code einer fire-Zeile steht `#line` mit ihrer Nummer und, wenn sie wechselt, ihrer Datei; nach jeder Funktion nennt sich die C-Datei wieder selbst. So zeigen gdb, die Meldungen des C-Compilers und Absturzberichte fire-Zeilen: `gdb -ex "break main.fire:7"` hält an der Zeile. `"lineDirectives": false` im Ziel von
`fire.native.json` schaltet es ab, `FIRE_C_COMMENTS=1` schreibt die Instruktionen als Kommentare dazu (im Debug-Build immer).

<a id="zeilennummern-kosten-und-alternativen"></a>

Die Direktiven kosten zur Laufzeit nichts und beim Übersetzen wenig: für den C-Compiler zählt die Menge der Anweisungen, nicht die der Zeichen.

## Teilfunktionen großer Funktionen

Ein C-Compiler braucht für eine riesige Funktion überproportional lange: der Konstruktor aus dem Hauptfenster von spark brauchte mit gcc `-O2` allein 56 Sekunden. Eine Funktion mit mindestens 32 KB C und **ohne Schleife** wird deshalb in Stücke zu etwa 12 KB zerlegt (`SplitParts`; `FIRE_PART_KB` ändert die Grenze). Ihre Variablen liegen dann
im Frame, jedes Stück ist eine eigene Funktion `fN_part3(FR)`, die sagt, wohin es weitergeht. Funktionen mit Schleifen bleiben ganz, damit ihre Variablen in Registern bleiben. Geschnitten wird nur auf der äußersten Ebene und nie zwischen einer Marke und einem Sprung dorthin; nicht in Debug-Builds, nicht mit `try`.

## Debug-Builds

`-m debug` baut das Programm für den Debugger von spark ([NATIVE_DEBUG_PROTOCOL.md](NATIVE_DEBUG_PROTOCOL.md)), mit `-O0 -g` (MSVC `/Od /Zi`) und Symbolen. Nur ein Debug-Build ist so debugbar.

* **Schattenstapel**: jede fire-Funktion hat eine Hülle, die einen `DbgFrame` auflegt: Funktion, Adressen ihrer Variablen, `this`, die Stelle.
* **Haken**: `FIRE_DBG_L(quelle, zeile, zustand)`, wo eine Zeile beginnt, und an jedem Sprungziel. Ohne Debugger ist das ein nicht genommener Sprung.
* **Unsichtbar für Schritte** ist, was innerhalb einer Instruktion läuft: Getter, Setter, Destruktoren, Operatoren, Vorgabewerte, `ToString()`, Lambdas eines Natives. Die VM hält an denselben Stellen.
* **Tabellen** je Funktion nennen die Variablen jedes Scopes, dazu Globale, Felder, Quellen mit SHA-256.
* **Der Agent** (`fire_debug.h`) ist ein eigener Thread (FreeRTOS: eine Task). `FIRE_DEBUG=tcp:127.0.0.1:PORT;token=T` verbindet das Programm beim Start und lässt es vor der ersten Instruktion warten; `stdio` und die Konsole eines ESP32 sind gerahmte Transporte.
* **Werte** liest ein angehaltener Thread selbst, unter seinen eigenen Sperren; die anderen laufen weiter. Der Agent ruft nie fire-Code zum Anzeigen auf.
* **Ausnahmen** hat ein Debug-Build immer; eine, die kein `catch` nähme, hält vor dem Abrollen an.

## Ohne Optimierung

Ein Compiler ohne Optimierer (`-O0`, tcc) ruft jede kleine `static inline`-Funktion wirklich auf. Unter `FIRE_UNOPT_MACROS` (tcc; gcc und clang mit `-O0`) sind die häufigsten deshalb Makros mit demselben Ausdruck; `-DFIRE_NO_UNOPT_MACROS` schaltet sie zum Eingrenzen ab. Mit Optimierer sind sie nicht da. In den Programmen von `tests/bench` läuft der Code damit
bis zu neunmal so schnell wie mit den Funktionen. Das größte verbliebene Stück unter tcc 0.9.27: es kopiert jeden `Value` mit einem Aufruf von `memmove` (12 bis 25 % der Instruktionen).

<a id="messwerte"></a><a id="benchmarks-vor-und-nach-dem-c-port"></a><a id="klassen-deskriptoren-statt-switch-in-den-hooks-der-runtime-roadmap-9-a0"></a>

## Messwerte

Geschwindigkeit gegen C, Go und andere Sprachen: [BENCHMARKS.md](../BENCHMARKS.md), die Programme liegen in `tests/bench`.

<a id="speicher-von-forge-c-beim-übersetzen-30112026"></a>

### Speicher von forge beim Übersetzen

Der Generator arbeitet in jeder Runde auf einer Arena, die danach geleert wird (`FcCtx.scratch`, `fgOnScratch`). Was spätere Runden lesen, legt `FG_PERM` in der Arena des Kontexts an. Der Text einer Funktion liegt in eigenem Speicher und wird ersetzt. `FORGE_ARENA_POISON=1` sperrt jeden Block der geleerten Arena: ein Zugriff danach stürzt mit der Stelle ab; so prüft man eine
Änderung am Generator.

spark (rund 4 300 Funktionen) braucht 569 MB für das C, mit `--split on` 676 MB: 251 MB das Frontend, 114 MB die Runden, der Rest der Zusammenbau. Darunter ginge es nur mit einem Frontend, das seinen Speicher nach dem Compiler abgibt; dafür müsste der Compiler die Namen und Attribute kopieren, die er heute im Syntaxbaum lässt.

### Rechenarbeit von forge beim Übersetzen

In Befehlen gezählt (callgrind): `forge bytecode` von spark ohne das Prüfen der Standard-Packages 24,5 Milliarden vorher, 18,6 danach; die Typprüfung darin 10,5 vorher, 5,1 danach. Das Prüfen der Standard-Packages bei jedem Start: 2,2 Milliarden vorher, 0,2 danach (`.source-files`, [building.md](../packages/building.md)). Zwei Fragen stellte sie millionenfach neu:

* **`NameOf`** (typechecker1.c) merkt sich im `FcTC`, wofür ein geschriebener Name unter den Namespaces seiner Datei steht.
* **`PlainComparison`** (typechecker2.c) fragt nur die Klassen, die den Operator haben (`OperatorClasses`), nicht jede des Programms.

## Threads

Entwurf und Regeln der Sprache: [THREADING_DESIGN.md](THREADING_DESIGN.md). Ein Programm mit `fire`, Aktoren, `sync`, `leave`, `terminate` oder `catch threads` bekommt `FIRE_THREADS`; alle anderen zahlen nichts.

* **Ohne die GIL** (`FIRE_NO_GIL`) laufen Programme auf Linux, macOS und Windows, in jedem Modus: ein fire-Thread ist ein Task auf einem Pool von Threads des Systems. Jeder Thread besitzt seine Objekte; die Handle-Tabelle besteht aus Segmenten, die sich nie bewegen; Strings werden an der Grenze kopiert; was geteilt ist, zählt atomar.
* **Mit der GIL** laufen die Ziele mit eigenem Scheduler (DOS, Windows 3.x, wasm), FreeRTOS und jedes Programm mit `FIRE_GIL`: eine faire Ticket-Sperre, die an sicheren Punkten abgegeben wird (Rücksprung einer Schleife, Eintritt einer Funktion, jedes Warten).
* **Globale Variablen** schützt eine Lese-/Schreibsperre: das Hauptprogramm hält die Schreibseite, solange es läuft, ein Thread liest mit der Leseseite. Schreiben, auch der Aufruf einer Methode eines Objekts der Globals, läuft in einer **Sektion**.
* **Strangwerte** (`g_unwind`, `g_handlers`, der temporäre Pool, ...) stehen in einer Liste (`FIRE_THREAD_VARS`): thread-lokale Variablen, der Zustand des Tasks, oder ein Struct am Task, wo es kein `thread_local` gibt.
* **`taking x`** kopiert im Aufrufer, `sync` schreibt zurück. `leave` und `terminate` rollen den Strang ab wie eine Ausnahme, die kein `catch` nimmt; `finally` läuft.
* **Eine unbehandelte Ausnahme** eines Threads geht nach seinem Abbau an `catch threads` des Hauptprogramms, sonst endet das Programm wie bei einer eigenen.

### Sektionen ohne die GIL

Es läuft immer nur eine Sektion (`g_sectHeld`); wer wartet, parkt als Task und belegt keinen Thread des Pools. Das ist eine Bedingung, keine Verfeinerung: warteten Threads an der Sperre selbst, könnte der Task in der Sektion seinen Thread verlieren, und niemand wäre mehr da, ihn weiterlaufen zu lassen. Bedient das Hauptprogramm Sektionen, lässt
es die Globals dafür einmal los, höchstens 2 ms am Stück (`FIRE_DRAIN_MS`); solange nehmen sich die Threads ihre Sektionen selbst. 300 000 Schreibungen eines Threads dauern so 0,2 bis 0,8 Sekunden.

**Natives von Packages** laufen unter einer Sperre je Package (`"threadSafe": true` im Manifest: ohne). Die Reihenfolge ist: Sperre der Globals vor der eines Packages. Ein Native, dessen Argumente nicht in die Globals führen, hält deren Leseseite nicht.

## Plattformen und Ziele

### Plattformschicht

Was vom Betriebssystem oder Board abhängt, steht in einem Ordner je Plattform: `native/platform/<name>/fire_platform.h` (C) und `fire_platform.hpp` (für Natives in C++). Die Laufzeit braucht davon wenig: eine monotone Uhr, das Ende des Programms, Mutex und Bedingungsvariable, Threads, ein Zeiger je Task. Die Ordner sind klein und zeigen auf die
gemeinsamen Umsetzungen in `native/platform/std/`; dort liegt auch der eigene Scheduler (`fire_sched.h`, der Wechsel des Kontexts je Architektur in `sched/`).

**Alles andere bringen die Packages mit**: Dateisystem, Netz, TLS, Geräte, GPIO, Ton, Anzeige. Das Manifest nennt je Plattform eine Datei (`platformSources`), und mit `uses` die Packages, deren Schicht es benutzt (graphics die von io).

Eine eigene Plattform ist ein Ordner mit diesen Headern; das Ziel nennt ihn mit `platformPath`. `native/sim` ist ein FreeRTOS auf pthreads, mit dem ein FreeRTOS-Programm auf dem PC läuft.

### Ein Ziel, ein Compiler, eine Toolchain ergänzen

* **Compiler** (`native/runtime/cc/`): `fire_cc.h` wählt eine Datei je Familie (gcc und clang, MSVC, Open Watcom, sonst `generic`). Sie definiert, was C nicht überall gleich sagt (`FIRE_COLD`, `FIRE_LIKELY`, `FIRE_NORETURN`, `FIRE_FAR`, ...) und wo die C-Bibliothek anders rechnet. Ein neuer Compiler ist eine Datei und eine Zeile.
* **Toolchain** (`native/forge/build/toolchain.c`): wie der Compiler gefunden und gerufen wird.
* **Ziel** (`native/forge/gen/native.c`, die Tabelle der eingebauten Ziele): Symbole für `#if`, Breiten, Plattform, Toolchain, Einsprung, verfügbare Imports, Stack eines Threads.

### Die alten PCs (Open Watcom)

Die Sicht des Benutzers steht in [Old PCs](../targets/dos.md). Was man beim Ändern wissen muss:

* **`dos16`**: Real Mode ab 8086, Huge Model: Zeiger rechnen über Segmentgrenzen. Jede Funktion hat ein eigenes Segment, denn eins fasst 64 KB. Gebunden wird die C-Bibliothek des Large Model (die des Huge Model passt nicht in ein Segment). Daten von Arrays dürfen über 64 KB groß sein; Löschen, Kopieren und Datei-Ein-/Ausgabe gehen in Stücken bis zum Segmentende (`FIRE_CC_ZERO`, `FIRE_CC_COPY`, `FIRE_CC_IO_STEP`).
  Threads sind Aufgaben des eigenen Schedulers: der Timer-Interrupt setzt nur ein Merkmal, gewechselt wird an sicheren Punkten.
* **`dos32`**: flacher Speicher ab 386 mit dem Extender DOS/32A, der in der .exe steckt.
* **`win16`**: der Stack (32 KB) kommt über die Option `stack` des Linkers in den Kopf der Datei - `-mstack-size` erreicht ihn dort nicht. Handles vergleicht man mit 0, nicht mit `NULL` (im Huge Model ein `__huge`-Zeiger). Jede Aufgabe hat ein eigenes Stack-Segment, darum ohne Stack-Prüfung von Watcom; Fensterprozeduren laden ihr Datensegment selbst.
* **`bios16`**: ein PC ohne Betriebssystem. Der Bau schreibt eine Diskette (`<programm>.img`, FAT12, `build/bootimage.c`) mit Bootsektor, `FIRE.EXE` und den Dateien aus `disk/`. `fire_bios16_libc.h` beantwortet die Dienste von `int 21h`, die Watcoms C-Bibliothek ruft; `bios16-dos` dazu die lesenden Dateifunktionen. `nofarcalls` beim Binden ist nötig: QEMU rechnet einen umlaufenden Near-Call falsch. `-DFIRE_BIOS_TRACE21`
  meldet Dienste, die niemand beantwortet.

### Zielkonfiguration (`fire.native.json`)

Gesucht wird sie ab dem Ordner der Quelle nach oben, oder mit `--config`:

```json
{
  "engine": "native",            // was `build` erzeugt: "vm" (Vorgabe) oder "native"
  "target": "my-board",          // sonst dieser Rechner
  "toolchain": "gcc",            // für Ziele ohne eigene; sonst die erste gefundene
  "stripping": 3,                // was wegfällt (siehe "Größe des Programms")
  "optimize": "speed",           // "speed" oder "size"
  "globalJobs": "safepoints",    // wann das Hauptprogramm `fire global` abarbeitet: "safepoints", "sleep", "sync"
  "linkage": "source",           // "source", "static", "shared", "plugin"
  "split": "auto",               // mehrere Übersetzungseinheiten: "auto", "on", "off"
  "pch": true,                   // der vorkompilierte Kopf der Laufzeit
  "targets": {
    "my-board": {
      "extends": "freertos",     // ein eingebautes Ziel oder eins aus dieser Datei; hier stehen nur Abweichungen
      "includes": ["FreeRTOS.h", "task.h", "semphr.h"],
      "defines": ["FIRE_THREAD_PRIORITY=3", "FIRE_THREAD_STACK_BYTES=6000"],
      "entry": { "name": "board_fire_main", "kind": "function", "externC": true },
      "floatWidth": 32, "stackBytes": 6000, "toolchain": "my-gcc"
    }
  },
  "toolchains": {
    "my-gcc": { "extends": "gcc", "compiler": "/opt/arm/bin/arm-none-eabi-g++", "optimization": "-Os", "args": ["-mcpu=cortex-m4"] }
  }
}
```

* **Ein Ziel** hat `extends`, `platform`, `platformPath`, `includes`, `defines`, `entry` (`kind`: `process` oder `function`), `compileArgs`, `linkLibs`, `supportsThreads`, `floatWidth`, `intWidth`, `arrayWidth`, `wordWidth`, `stackBytes`, `symbols`, `imports`, `embedded`, `toolchain`, `optimize`, `stackTrace`, `lineDirectives`, `memoryReserve` (die Reserve für die `OutOfMemoryException`, Bytes oder `"4 KB"`: [STACKTRACE.md](STACKTRACE.md), Abschnitt 14).
* **Eingebaute Ziele**: `windows`, `linux`, `macos`, `esp32`, `esp8266`, `freertos`, `wasm`, `dos16`, `dos32`, `win16`, `bios16`, `bios16-dos`.
* **Toolchains** haben ein `kind`: `gcc`, `clang`, `msvc`, `custom` (ein eigener Befehl mit `{cpp}`, `{dir}`, `{out}`, `{args}`, `{libs}`) oder `files` (nur die Quellen, wahlweise als ESP-IDF-Komponente). `"strip": false` lässt die Symbole stehen.
* **Rangfolge**: Befehlszeile, dann Projekt oder Direktive der Quelle, dann diese Datei, dann das Ziel.
* **Ein fremdes Ziel ist immer nativ**: die VM gibt es nur für den eigenen Rechner. `--engine vm` mit einem fremden Ziel ist ein Fehler.

<a id="optimierungsrichtung---optimize-speedsize"></a>

### Optimierungsrichtung (`--optimize speed|size`)

`size` ist die Vorgabe der Ziele von Open Watcom, `speed` die aller anderen. `size` wählt `-Os` mit einer Sektion je Funktion (MSVC `/O1 /Gy /Gw`), lässt den Linker Unbenutztes wegwerfen und bettet nichts über die Wahl des Compilers hinaus ein (`FIRE_OPTIMIZE_SIZE`). Ein Beispiel mit `Dictionary` und gcc: 121 KB und 0,93 s statt 178 KB und 0,49 s. Ein Debug-Build
bleibt ohne Optimierung.

### WebAssembly

`-t wasm` baut mit Emscripten eine einzige `.html` ([Browser](../targets/wasm.md)). `emcc` läuft mit `-std=gnu11` (`EM_ASM`) und `-sASYNCIFY`: `Sleep` und das Warten auf Fenster geben den Thread an die Seite zurück. fire-Threads sind Aufgaben des eigenen Schedulers auf den Fibers von Emscripten.

### ESP32 und FreeRTOS

* `forge build -t esp32 -o <projekt>/main` schreibt eine Komponente von ESP-IDF; spark macht daraus ein ganzes Projekt, flasht und verbindet sich ([ESP32](../targets/esp32.md)).
* `app_main` startet das Programm auf einer eigenen Task: die von ESP-IDF hat nur 3,5 KB Stack (`FIRE_MAIN_STACK_BYTES`, Vorgabe 16384). Ein zu kleiner Stack eines Threads ist die häufigste Fehlerquelle (`FIRE_THREAD_STACK_BYTES`, `stackBytes`).
* `freertos` ist jedes Board mit FreeRTOS: das Board ruft `fire_start` aus einer Task. Der Zeiger je Task braucht einen freien Platz (`FIRE_TLS_INDEX` kleiner als `configNUM_THREAD_LOCAL_STORAGE_POINTERS`).
* **Debuggen** geht gerahmt über die Konsolen-UART (`freertos`: stdio); das Programm wartet beim Start 3 Sekunden auf den Debugger.

### Die eigene Anzeige

Fenster bringt das Package `windows` mit (`packages/windows/native/`), VM und nativer Build benutzen denselben Code. `fire_display_desktop.h` wählt beim ersten Fenster Wayland, X11, Win32, Cocoa oder das Canvas der Seite; `FIRE_DISPLAY=x11|wayland|win32|cocoa|web|headless` fragt nach einem. Gelinkt wird nur, was das System immer hat; der Rest wird zur Laufzeit geladen. Die Schnittstelle steht in
`fire_display_c.h`, Entwurf und Funktionen in [UI_PLATFORM.md](UI_PLATFORM.md) und [GRAPHICS_LAYER.md](GRAPHICS_LAYER.md). Die Tests laufen mit `FIRE_DISPLAY=headless` und `-DFIRE_DISPLAY_SELFTEST`, das eine feste Folge von Ereignissen einspeist.

## Größe des Programms

Der Generator übersetzt nur, was vom Programm aus erreichbar ist: eine Funktion entsteht beim ersten Aufruf, eine Klasse beim ersten `new`; eine Weiche zieht die Methoden aller gemachten Klassen nach. Statische Initialisierer aller Klassen laufen wie in der VM. Was per Name erreichbar ist:

* **Reflection**: `Reflect.Get/Set/Has`, Selektoren und Probes halten die Felder und Properties der gemachten Klassen, `Reflect.Call` ihre Methoden, `Reflect.New` die Konstruktoren der Klassen in den Tabellen.
* **Literale**: ruft eine Funktion die Reflection, bleibt jeder Text darin, der eine Klasse oder einen Member nennt (`Reflect.New("Dog", [])`). Ein Name, der erst zur Laufzeit entsteht, zählt nicht.
* **JSON**: Schreiben zieht nichts nach, Lesen die Klassen der deklarierten Typen mit Unterklassen; ein Platz ohne Klasse (`any`) alle.
* **`[Keep]`** behält eine Klasse mit allen Members oder einen Member.

Wie viel wegfällt, sagt `--stripping` (Projekt und `fire.native.json`: `"stripping"`):

| Stufe | was bleibt |
|---|---|
| `0` `none` (`--keep-all`) | alles, wie in der VM |
| `1` `protected` | jede Klasse und jeder öffentliche Member; ein privater oder geschützter nur, wenn das Programm ihn erreicht |
| `2` `methods` | jede Klasse mit Konstruktoren, Feldern und Properties; eine Methode nur, wenn das Programm sie benutzt |
| `3` `all` (Vorgabe) | was das Programm erreicht |

Sucht das Programm zur Laufzeit etwas, das fehlt, wirft es eine `ReflectionException`, die sagt, was zu tun ist: `Class 'Ghost' was left out of the build (stripping 3). Add [Keep] to 'Ghost' or use stripping <= 2.` Die VM lässt nichts weg; nur in diesen Fällen verhalten sich beide verschieden. Ein Debug-Build
lässt dasselbe weg; der Debugger sagt es, wenn eine Auswertung etwas Fehlendes braucht.

Ein minimales Programm mit `ui` (gcc 13 `-O2`): 2,76 MB C und 56 Sekunden in Stufe 3, 8,75 MB und rund 150 Sekunden in Stufe 0. Stufe 1 und 2 lohnen sich für `ui` nicht.

**Bibliotheken**: mit `static` werden sie in Stufe 2 und 3 für das Programm gebaut und behalten nur, was es erreicht (`FgDemand`; ihr Schlüssel im Cache nennt es). Mit `shared` und `plugin` behalten sie ihre ganze Schnittstelle: was ein Plugin braucht, weiß beim Bau niemand.

**Reflection in Tabellen** (`gen/reflection.c`): Zugriffe nach Namen suchen binär in sortierten Tabellen mit kleinen Funktionen. Eine große Funktion mit einem Test je Name wäre für den C-Compiler viel teurer.

`forge build --stats` zeigt, welche Funktion wie viel braucht.

## Bauen

`forge build programm.fire --engine native [-t ziel] [--toolchain t] [-o datei]`. `forge native` schreibt nur das C. Alle Optionen: [forge](../tools/forge.md).

<a id="das-c-in-mehreren-einheiten-split-native_splitmd"></a>

### Mehrere Einheiten und der Cache der Objekte

Ab 2 MB C wird das Programm auf mehrere Dateien verteilt, die nebeneinander übersetzt werden (`"split"`), und jede Datei kommt nach ihrem Inhalt in einen Cache: nach einer kleinen Änderung übersetzt der C-Compiler nur, was sich geändert hat. Beides beschreibt [NATIVE_SPLIT.md](NATIVE_SPLIT.md). `--quick` übersetzt das Programm mit `-O0`, die Natives der Packages weiter mit
Optimierung.

### Bauzeiten (`FIRE_BUILD_TIMES`) und der Cache der Programme

`FIRE_BUILD_TIMES=1` schreibt die Zeit jeder Phase und jedes Befehls auf stderr, dazu die CPU-Zeit des Compilers je Einheit und die Größe des C. Ein Bau mit `--verbose` tut es auch
(`FIRE_BUILD_TIMES=0`: nicht).

Ein Bau, dessen Dateien, Befehle und Compiler genau die eines früheren sind, nimmt dessen Programm aus dem Cache (gcc, clang und tcc; `FIRE_PROGRAM_CACHE=0` schaltet ihn und den der Objekte ab). Das geht, weil der Generator für dasselbe Programm Byte für Byte dasselbe C schreibt. Der Cache liegt unter `~/.local/share/fire/cache/native` (Windows `%LOCALAPPDATA%\fire\cache\native`, macOS
`~/Library/Application Support/fire/cache/native`, sonst `FIRE_NATIVE_CACHE`); `ember cache` zeigt und leert ihn.

<a id="precompiled-headers"></a>

### Vorkompilierte Köpfe der Laufzeit (PCH)

Jede Einheit beginnt mit denselben Schaltern und `fire_rt.h`. forge übersetzt diesen Vorspann einmal (`build/pch.c`) und gibt ihn den Einheiten mit. gcc, clang und MSVC; nicht tcc, Open Watcom, Emscripten, und nicht in einem Debug-Build mit MSVC.

* Die Objekte sind mit und ohne ihn Byte für Byte gleich.
* Er liegt im Cache des Benutzers unter einem Schlüssel aus Compiler, Befehl, Vorspann und dem Text aller Dateien darin: ein veralteter wird nie genommen. Die neuesten 16 bleiben.
* **Er bricht keinen Bau**: scheitert er, binden die Einheiten die Laufzeit als Text ein, und das Protokoll sagt es einmal. Aus mit `FIRE_PCH=0` oder `"pch": false`.
* `forge prepare-headers` baut die häufigsten im Voraus; spark ruft das beim ersten Start auf.

Er lohnt sich bei Schnellbuilds, Debug-Builds und vielen kleinen Einheiten (rund 30 % weniger Compilerzeit), bei großen Einheiten mit `-O2` kaum.

### Win32-Ressourcen

`build/builder.c` übersetzt `.rc`-Dateien eines Projekts (Build-Aktion `build`, ohne Eintrag; [Projects](../tools/projects.md)) mit dem Ressourcen-Compiler der Toolchain (`rc`, `windres`, `llvm-rc`) und bindet sie ein. Ohne Ressourcen-Compiler ist das ein Fehler; tcc und Open Watcom lassen sie mit einer Zeile im Protokoll aus.

**TinyCC unter Windows** (0.9.27, die Fassung von `forge toolchain-setup tcc`): ihre Köpfe und Importlisten sind die von Windows XP und unvollständig. `nbTccWinsock` (`build/builder.c`) stellt
`native/runtime/tcc/include` und `/lib` davor. Die Köpfe dort nehmen mit `#include_next` den von tcc und ergänzen ihn - `windows.h` (Text, SRW-Sperren, Fasern, Stapelspur), `math.h`, `stdlib.h` -
oder ersetzen einen fehlenden (`winsock2.h`, `wincrypt.h` für SChannel, `mmsystem.h`, ...); die `.def` nennen die Funktionen der DLLs. Fehler dieses Compilers, um die Laufzeit und Generator herumgehen:
- Ein Vergleich (auch jede Umwandlung nach `bool`) als **letztes** Argument eines Aufrufs, der ein `Value` als Wert bekommt, überschreibt die Adresse der Kopie: solche Argumente stehen in `FIRE_TRUTH(...)`.
- Ein Literal eines Structs, dessen letztes Mitglied eine namenlose Union ist, wird ohne Namen der Mitglieder ganz 0: die Makros der Werte nennen sie (`.kind = ...`).
- `rint`, `lrint`, `trunc` seiner `math.h` lassen je Aufruf ein Register der FPU belegt, `fabsf`, `hypotf`, `logb` übersetzt es nicht: eigene Fassungen.
- `__asm__("name")` an einer Deklaration bindet der Linker nicht: `#extern` holt die Funktion beim ersten Aufruf mit `GetProcAddress` (`FIRE_EXTERN_OF`).

Ein Test im Repository fehlt (er brauchte das Archiv von tcc); geprüft wurde unter Wine mit der ausgelieferten Fassung.

* **Symbol und Versionsinfo** aus den Einstellungen schreibt `build/peres.c` als `fire_project.rc` und `fire_project_icons.res` in den Bauordner. So hat sie auch ein Programm, das unter Linux für Windows gebaut ist. Die Bilder stehen in einer selbst geschriebenen `.res`, weil jeder Ressourcen-Compiler die Bilder einer `.rc` ab 1 zählt und sie mit denen der eigenen `.rc` zusammenstießen.
* **Eigene Ressourcen gewinnen**: haben sie `VERSIONINFO` oder ein `ICON 1`, kommt kein erzeugtes dazu.
* **Ohne Ressourcen-Compiler** trägt forge Symbol und Versionsinfo nach dem Binden ein (nur unter Windows).
* **Dateitypen** (`fileTypes`) bekommen ihre Symbole in derselben Datei. Ihre Liste steckt als Ressource `fire:fileTypes` in jedem Programm, auch für die VM; `Setup.FileType.Declared()` liest sie.

### Desktop-Eintrag und Dateitypen (Linux)

Ein Programm mit Fenster bekommt neben sich `<name>.desktop`, sein Symbol als PNG in den üblichen Größen und `<name>-mime.xml` für seine Dateitypen (`build/desktop.c`). Der Eintrag nennt absolute Pfade des Bauorts, weil er keine relativen kennt; wer das Programm woanders installiert, schreibt sie neu. `"desktopEntry": false` schaltet es ab.

<a id="getrennte-übersetzung-linkage-roadmap-9"></a>

## Getrennte Übersetzung (`linkage`)

Mit `"linkage": "source"` (Vorgabe) sieht der Generator das ganze Programm auf einmal. `--linkage static` macht aus dem Prelude (`core`), jedem Import und jeder Bibliothek des Projekts eine statische Bibliothek im Cache; nur das Programm selbst wird bei jedem Bau übersetzt. `shared` macht Shared Libraries daraus und erlaubt Plugins.

### Module

* **Ein Modul** ist das Prelude, ein Import, eine Bibliothek des Projekts oder das Programm. Code gehört zum Modul der Quelle, in der er steht: die Methoden einer `class extends List` in `linq` gehören zu `linq`.
* **Eine Bibliothek** entsteht in einem eigenen Lauf des Generators, der nur ihre Klassen und die der Module sieht, die sie braucht (`LibraryView`). Ihr C hängt nicht davon ab, welches Programm sie benutzt.
* **Jedes Modul bedient seine eigenen Klassen**: seine Weichen, Feldhelfer und Typtests gehen nur über diese. Ein Objekt einer fremden Klasse geht über Tabellen der Member (`FireMembers`), die jedes Modul für seine Klassen schreibt; `fireFindMethod`, `fireGetField` und `fireIsOf` suchen darin.
* **Feldhelfer eines Moduls** sind Daten: Ein `FireFieldDesc` (`fd_<feld>`) beschreibt das Feld je Klasse (`FireSlot`: Platz, Zahl oder Wert, Art, Breite, Besitzer eines nicht
  öffentlichen Feldes, eine Prüffunktion je Typ, `ck_`). `gf_`, `sf_` und `fp_` sind ein Aufruf von `fireFieldGet`, `fireFieldSet` und `fireFieldPtrOf` mit dieser Beschreibung; dort
  stehen Proben, Threads und die Suche über die Tabellen einmal für alle. Eigenschaften, Einheiten, Felder von `frozen`-Klassen und halbe Plätze behalten eine erzeugte Funktion (`fget_`, `fset_`, `fptr_`), die
  in der Beschreibung steht. Kennt der Generator die Klasse und beweist die Typprüfung, dass der Wert passt, setzt der Code den Platz selbst (`fieldPut`) und ruft den Helfer nur für Proben,
  Threads und zerstörte Objekte. Eine Eigenschaft, die nur eine Zahl zurückgibt (`Count`), liest er am Ort. Ein Programm aus einem Stück hat weiter seine eigenen Helfer.
* **Das Programm** kennt als einziges alle Klassen. Es ruft Members von Bibliotheken direkt, wo der Typ es sagt, und schreibt die Deskriptoren, JSON-Tabellen und Debug-Tabellen.
* **Von Hand geschriebene Spezialisierungen** (`operator[]<int>` von `List`) ruft auch ein Programm, das andere erweitern (`shared`, Plugins), direkt: nach einem Test, dass das Objekt genau von dieser Klasse ist (`GuardedMethod`); sonst geht es den allgemeinen Weg. Jedes Modul hat für einen Typ wie `int` seinen eigenen Deskriptor, darum vergleicht `targSame` über Module hinweg den Typ und nicht nur die Adresse.
* **Zahlen, die erst das Programm festlegt** (Nummern von Klassen, Einheiten, Enums, `catch`-Typen, Quellen), liest eine Bibliothek aus Tabellen des Programms (`fire_mb_<m>`, `fire_units_<m>`, `fire_enums_<m>`, `fire_exct_<m>`, `fire_dbgsrc_<m>`).
* **Natives in C** stehen im Modul ihres Imports, wenn sie für sich stehen, sonst im Programm; andere rufen sie über `fire_cn_<funktion>`. So gibt es ihren Zustand einmal.
* **Schalter** (Ausnahmen, Threads, Reflection, JSON, ...) gelten für alle Module; für jede Kombination gibt es eine eigene Fassung im Cache. Es ist die kleinste Menge, mit der kein Teil
  (Modul oder Programm) beim Erzeugen noch einen Schalter dazunimmt. forge erzeugt alle Teile mit einer Menge und nimmt, was herauskommt, als nächste, bis nichts dazukommt. Es beginnt mit dem,
  was die erste Runde des Generators je Teil von sich aus einschaltet (`fgFirstSwitches`; eine von vier bis fünf Runden, ohne den Text): das gehört immer zum Ergebnis und ist fast immer schon
  alles, dann wird jedes Modul einmal erzeugt. Was ein Modul so zeigt, liegt als `<modul>.switches` im Cache, unter dem Schlüssel des Moduls ohne Schalter. Ein zweiter Durchgang über alle Teile
  bleibt, wo ein Schalter erst durch die anderen Teile entsteht (JSON in `List<defined int>` einer Klasse des Programms: erst der Bedarf von `json` schaltet im Programm `defined`-Teile ein).
* Über Modulgrenzen wird nicht eingebettet, eine LTO gibt es nicht. Der Linker wirft weg, was keine Tabelle nennt.

### Cache und Schnittstelle

Der **Schlüssel** einer Bibliothek ist ein Hash über alles, wovon ihr C und ihr Objekt abhängen: Generator, Köpfe der Laufzeit nach Inhalt, Feature-Stufe, Toolchain, Ziel, Modus, Breiten, Stack-Traces und Wächter, Quellen, Natives, Schalter die eigene Schnittstelle und die der Module, die sie braucht. Die eigene hängt nicht vom Programm ab: ein Typparameter einer Bibliothek (`K` in `Dictionary<K, V>`) bleibt einer, auch wenn das Programm ein `enum K` hat, und ein Name meint in ihr nie eine Klasse oder ein Enum des Programms. Im Ordner liegen das C, die Bibliothek und die **Schnittstelle** `<modul>.fireiface` (Klassen,
Felder mit Layout, Members, Exporte, Bedarf; dazu ihr Hash `Abi`). Sie wird zuletzt geschrieben: ohne sie gilt die Bibliothek als nicht da. Ändert sich nur der Code einer Bibliothek und nicht ihre Schnittstelle, bleiben die, die sie brauchen.

* **Feature-Stufe** ([BYTECODE.md](BYTECODE.md#formatversion-und-feature-stufe)): nativer Code ruft die Laufzeit direkt. Jedes Modul und jedes Plugin nennt deshalb die Stufe, für die es gebaut ist, und ein Programm lehnt eine höhere ab.
* **E6003**: greift eine Bibliothek auf ein Mitglied zu, das es in dieser Fassung eines Packages nicht gibt, endet der Bau mit der Stelle ([errors](../tools/errors.md)).
* **Deklariert das Programm eine Klasse einer Bibliothek neu** (eine eigene `Exception`), baut `shared` stattdessen mit `source` und sagt es; `static` baut eigene Bibliotheken dafür.

### Ziele

* **`static`**: Desktop mit gcc, clang, tcc, MinGW und MSVC, und wasm. Beim ESP32 stehen die Module als eigene Dateien in der Komponente; ESP-IDF übersetzt sie.
* **`shared`**: Linux und macOS mit gcc oder clang, Windows mit MinGW. Die Bibliotheken liegen neben dem Programm. Beim Start prüft es Stufe und Schnittstelle jeder Bibliothek (`fire_level_<m>`, `fire_abi_<m>`) und endet mit einem Text und Exitcode 70, wenn eine nicht passt. Andere Ziele und Toolchains bauen `static` und sagen es im Protokoll.
* **Windows** ist anders, weil eine DLL nur aus DLLs importieren kann, nicht aus dem Programm: die Laufzeit ist eine eigene DLL; thread-lokale Werte liegen dort in einem Block je Thread (`fire_tl()`); was ein Modul vom Programm braucht, sind Zeiger, die beim Start gefüllt werden (`fire_link_<m>`, `fire_hostFind`). MSVC kann das nicht: seine statischen Initialisierer können nicht auf Daten einer DLL zeigen.

**`Library.Load` und `lib.Get(name, signatur)`** ([Native code](../language/18-native-code.md)): das Programm erzeugt für jeden seiner Texte, der eine Signatur ist, eine Funktion, die mit diesem C-Typ ruft (`fire_libThunk`). Eine Signatur, die erst zur Laufzeit entsteht, hat keine; `Get` sagt es.

<a id="plugins-phase-d-b"></a>

### Plugins

Ein fire-Plugin ist ein Modul, das für sich gebaut (`--linkage plugin`) und von einem laufenden Programm geladen wird. Der Bau schreibt die Shared Library und daneben `<name>.fireplugin`, den Bytecode für die VM. Die Sicht des Benutzers: [Native code](../language/18-native-code.md); wem was gehört und das Entladen: [PLUGINS.md](PLUGINS.md); die VM: [VM_C.md](VM_C.md#plugins).

* **Das Programm** muss mit `shared` gebaut sein. Es ist dann eine offene Welt: jede Klasse der Bibliotheken hat ihren Deskriptor, nichts wird ohne Prüfung direkt gerufen. Neben ihm liegt `<programm>.firehost` mit Schaltern und Schnittstellen; `--host <programm>` baut ein Plugin dafür.
* **Registrieren** (`fireRegisterPlugin`): Format (`FIRE_PLUGIN_FORMAT` 14), Feature-Stufe, Schnittstellen der Module und der Schlüssel der Konfiguration müssen passen. Dann bekommen Klassen, `catch`-Typen, Enums und Einheiten des Plugins die nächsten Nummern des Programms oder dessen vorhandene. Tabellen wachsen als Kopie; die alten bleiben für andere Threads gültig. Zuletzt laufen die statischen
  Initialisierer. Jeder Fehler ist ein Text in einer `LibraryException`.
* **Einheiten** werden nach Namen und Faktor verglichen; eine neue Dimension braucht einen freien Platz (`FIRE_NDIMS` ist mit Modulen 16).
* **`class extends`** in einem Plugin darf Methoden und Properties mit Rumpf hinzufügen, keine Felder: die Objekte legt das Programm an, ohne Platz dafür. Fügt ein zweites Plugin dieselbe Methode hinzu, lädt es nicht.
* **Natives in C++** sind eine eigene Kopie des Plugins mit eigenem Zustand. **Natives in C** gehören dem Programm; es exportiert jedes seiner Packages. Fehlt eins, sagt `Load` seinen Namen.
* **Debuggen**: das Plugin meldet seine Quellen beim Registrieren (`fire_dbgPlugin`), der Debugger setzt seine Haltepunkte, bevor es weitergeht.
* **tcc und MSVC bauen keine Plugins.** Ist tcc nur die Vorgabe des Rechners, nimmt forge gcc oder clang und sagt es. Weil ein mit MSVC gebautes Programm keine Plugins laden kann, sind die Editoren `spark.hex` und `spark.image` in spark eingebaut.
* **Es fehlen** benannte Argumente in Aufrufen des Programms auf Objekten eines Plugins (die Tabellen der Members kennen die Namen der Parameter nicht).

### Debuggen

Ein Debug-Build mit `static` debuggt wie sonst: die Bibliotheken tragen ihre Tabellen selbst.

### Der Bau der Module

* Bibliotheken, ihre Einheiten, die Natives und das Programm laufen durch einen Pool von Compilern (`FIRE_BUILD_JOBS`, sonst die Zahl der Kerne, höchstens aber einer je 1,5 GB freien Speichers), die teuersten zuerst. Das C entsteht nacheinander.
* Eine Bibliothek ab 2 MB C ohne eigene Natives wird auch geteilt.
* Jede Bibliothek entsteht in einer Region des Speichers von forge, die danach frei wird (`fcRegionBegin`/`fcRegionEnd`); es bleiben Schnittstelle, Schlüssel und Datei. `FORGE_ARENA_POISON=1` prüft das.

spark (27 Module, 4 Kerne): `--quick` 154 Sekunden mit leerem Cache, 53 mit allen Modulen darin; Release 523 und 141. Ein Programm mit `static` ist größer als mit `source`, weil eine Bibliothek mehr behält, als das Programm erreicht, und weil über die Grenze nicht eingebettet wird.

`FIRE_MODULES=1` erzeugt jedes Programm in Modulen, aber in einer Datei: für die Tests.

## Natives von Packages in der VM

Hat ein Package Natives, baut forge daraus für die VM eine Shared Library mit der C-ABI `native/abi/fire_pkg_abi.h` (`build/pkglib.c`): seine Quellen, die der Plattform dieses Rechners, `fire_rt.h` im Modus `FIRE_LIBRARY` und je Funktion eine Hülle. Ein Package kann fertige Bibliotheken mitbringen (`native.libraries`). Wie die VM sie ruft, steht in [VM_C.md](VM_C.md#pakete); wie man Natives schreibt, in
[Writing natives](../packages/natives.md).

## Zeiger (`unsafe`)

Ein Zeiger ist ein Wert (`K_PtrVar`, `K_PtrField`, `K_PtrObj`, `K_PtrElem`, `K_PtrByte`) auf eine Variable, eine Variable mit Prüfung, ein Feld oder ein Element. Ein Zeiger in ein Array oder ein Objekt trägt dessen Handle; Lesen und Schreiben prüfen Leben und Grenzen, in Performance nicht. Ein Zeiger auf eine lokale Variable, der ihre Funktion überlebt, zeigt ins Leere wie in C; in der VM lebt der Scope weiter.

In einem fire-Thread kann ein Zeiger zu etwas führen, das dem Hauptprogramm gehört: einem Global (`GlobalPtrV` markiert ihn), einem Feld oder einem Element. Lesen und Schreiben sind dann dasselbe wie mit dem Namen, also die Leseseite und eine eigene Referenz (`ptrReadThread`) oder eine Sektion (`ptrWriteThread`, Fall 6982).

Was `*p = v` prüft, bringt der Zeiger mit. `&obj.x` in einem `unsafe`-Block (`fpc_<Name>`, `fieldPtrPut`) trägt den Setter des Felds: Schreiben ist dann dieselbe Zuweisung wie `obj.x = v`, mit Prüfung, Zugriffsrecht und Proben. `&v` einer Variablen mit Array-, Klassen-, Enum- oder Lambda-Typ trägt eine Prüffunktion je Typ (`pck_…`, `PointedCheckFn`), bei Zahlen genügt ein Code im Wert. Ein `ref`-Argument bekommt nichts davon; es nimmt nur eine Variable genau seines Typs. Nennt der Typ der Variablen einen Typparameter (`T v`, `T a[]`, `List<T> l`), entsteht beim `&` der ganze Typ als Typargument, und der Zeiger trägt es (`varPtrOpen`). In der VM erledigen das `vmPtrPut` und `vmPtrCheck`. Fälle 6494, 6974 bis 6977.

## Prüfen

* `forge conformance native --engine all` führt die Gruppe `native` von `tests/cases` in der VM und nativ aus ([Testing](../tools/testing.md)). Beide müssen dasselbe drucken.
* `tests/linkage` prüft Module, Plugins, Weglassen, PCH, Ressourcen und die Pläne für MSVC, `tests/retro` die alten PCs.
* `forge buildplan` zeigt die Befehle eines Baus, ohne ihn auszuführen.
* `FIRE_C_COMMENTS=1` und `--keep` helfen beim Lesen des C.

## Offen

* Eine Bibliothek mit MSVC als DLL, und damit Plugins.
* Der Stackbedarf eines Threads wird nicht berechnet. Ohne Rekursion ginge es (der Aufrufgraph ist bekannt); heute stellt man ihn ein.
