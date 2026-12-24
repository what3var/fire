# Natives Backend (AOT): fire -> C

> **Stand 22.12.2026:** Die C#-Implementierung ist aus dem Repository entfernt (`src/`, `fire.sln`: die C#-VM mit M1, das C#-forge mit `fire.Native` und der
> C#-ember mit M3, zuletzt das C#-spark mit `fire.Testing` und `fire.Benchmarks`). forge ist C (`native/forge`), die VM ist C (`native/vm`), spark und ember sind
> fire (`tools/spark`, `tools/ember`). Dieses Dokument ist mit dem C#-Generator gewachsen: wo es `fire.Native`, `CppGenerator*.cs`, `TargetProfile*.cs`,
> `src/fire.Native/Toolchains/` oder andere C#-Dateien und -Klassen nennt, steht der Code heute unter denselben Namen in den Kommentaren von `native/forge/gen/`
> (der Generator), `native/forge/build/` (Builder, Toolchains, Bibliotheken der Pakete) und `native/forge/project/`. Die Befehle heißen `forge ...`
> ([forge](../tools/forge.md)); getestet wird mit `forge conformance` über `tests/cases` ([testing](../tools/testing.md)) statt mit `fire.Testing`; die Programme von
> `fire.Benchmarks` liegen in `tests/bench` ([BENCHMARKS](../BENCHMARKS.md)). Die Messungen und die Beschreibung des Wegs dorthin bleiben als Geschichte stehen.

Status: **experimentell**, Branch `aot`. Dieses Dokument beschreibt Ziel, Architektur, den aktuellen Stand und die Messwerte.

## Ziel

fire-Programme sollen sich auf Wunsch zu **richtig schnellen, eigenständigen Binaries** übersetzen lassen - auf dem Desktop
und auf einem ESP32 (FreeRTOS), wo die Sprache nur dann sinnvoll ist, wenn die Leistung stimmt.

## Entscheidung: den Code direkt als C einbetten

Der Bytecode wird **nicht** als Datenblock neben einem Interpreter ausgeliefert, sondern in **C-Anweisungen übersetzt**, die der
C-Compiler zusammen mit der Runtime sieht und optimiert. (Bis zum Branch `native-c` war es C++; der erzeugte Code hat nichts von C++ gebraucht,
C läuft mit jedem Compiler, auch denen der Mikrocontroller, und ist die Grenze, an der später getrennt übersetzte Bibliotheken zusammenkommen.) Dafür sprechen:

* Der C-Compiler erledigt die Typinferenz mit: `var i = 0` ist ein `Int(0)`, die Art des Werts steht zur Übersetzungszeit fest,
  und der generische `Value`-Pfad (Art prüfen, Einheit prüfen, rechnen) faltet sich zu nacktem `int64`-Code zusammen.
  Das haben wir gemessen (siehe unten): schon die *generische* Übersetzung ist mehr als 20x schneller als die VM.
* Kein Programmformat, kein Lader, kein Dispatch. Auf dem ESP32 liegt der Code als normaler Code im Flash (Firmware), nicht als
  Daten, die ein Interpreter erst lesen müsste.
* Jede fire-Funktion (statische Methode, Methode, Konstruktor, Lambda) wird eine C-Funktion; kleine werden vom
  Compiler eingebettet, der Rest bleibt ein Aufruf - genau so, wie man es erwartet.

Ein portables Binärformat braucht nur noch der **Interpreter** - und den braucht man nur, wenn Skripte auf dem Gerät *zur Laufzeit*
nachgeladen werden sollen (ohne neu zu flashen). Das ist ein eigener, späterer Schritt; die
AOT-Übersetzung hängt nicht davon ab.

## Architektur

```
Skript -> Lexer -> Parser -> Resolver -> Compiler -> Bytecode (LinkedProgram)
                                                        |
                          +-----------------------------+------------------------+
                          v                                                      v
                  C#-VM (Editor, Debugger)                       fire.Native (CppGenerator)
                                                                                 |
                                                      fire_program.c (C11) + native/runtime/fire_rt.h
                                                      [fire_natives.cpp (C++) + fire_rt_cpp.hpp: Natives in C++]
                                                                                 |
                                                                  gcc/clang/MSVC/xtensa-gcc -> Binary
```

* `src/fire.Native` - der Generator (`CppGenerator`), liest `LinkedProgram` und schreibt das Programm als C (`fire_program.c`). Die Runtime
  (`fire_rt.h`) steckt als Ressource in der DLL und wird daneben geschrieben.
* `native/runtime/fire_rt.h` - die Runtime in C11 (übersetzt auch als C++): `Value` (16 Byte), Arithmetik/Vergleiche mit schnellem Pfad und kaltem
  Fehlerpfad, Ausgabeformat identisch zu `Value.ToString()`. Ihr globaler Zustand liegt in der Einheit, die `FIRE_RT_IMPLEMENTATION` definiert (das Programm,
  oder die Bibliothek eines Packages für die VM).
* **Natives in C++** (die Natives der Packages, die noch C++ sind; die Bridges von `graphics` und `windows` sind C und Teil von `fire_program.c`): eine eigene Datei `fire_natives.cpp`, die
  `native/runtime/fire_rt_cpp.hpp` einbindet - `fire_rt.h` als C++ (Funktionen in `namespace fire`, mit C-Linkage, also *eine* Runtime für beide Dateien), die
  C++-Plattformschicht (`fire::plat`, `FIRE_PLATFORM_CPP_HEADER`) und die paar Überladungen mit Referenzen, mit denen die Natives geschrieben sind. Das Programm ruft
  jeden Native über eine C-Funktion `fire_nat_N` auf, die der Generator am Ende von `fire_natives.cpp` schreibt (und im Programm deklariert). Ein Programm ohne
  solche Natives (auch eines mit JSON) ist reines C.
* **JSON** (`#import "json"`): `native/runtime/fire_json.h` - die Engine in C (Schreiben, Parser, Lesen; dieselben Texte und Fehler wie `JsonMethods` der VM; was sie
  für sich braucht, kommt aus einer Arena des Aufrufs) und die Tabellen der Klassen des Programms, die der Generator dahinter schreibt (`kJsonClasses`, `jsonClassAt`, ...).
  Schreiben zieht keine Klassen nach; Lesen die der deklarierten Typen (mit Unterklassen und Feldtypen), ein Slot ohne Klasse alle; nicht serialisierbare Klassen nie ([JSON](../stdlib/json.md)).
* **Bauen** (`NativeBuilder.BuildCommands`): ohne Natives in C ein Aufruf des C-Compilers (`gcc -std=c11 ... -lm`); mit Natives wird das Programm zur Objektdatei
  übersetzt und vom C++-Compiler zusammen mit `fire_natives.cpp` gelinkt. Der C-Compiler gehört zum C++-Compiler der Toolchain (`g++` -> `gcc`, `clang++` -> `clang`,
  `em++` -> `emcc`, `x86_64-w64-mingw32-g++` -> `...-gcc`; MSVC: `cl /TC`), oder `toolchain.cCompiler`/`cStd`. Ein ESP-IDF-Komponent listet beide Dateien.
* `forge native <dateien> [-o out.c]` - Befehlszeile (schreibt mit Natives auch `fire_natives.cpp`).

### C statt C++: was der Generator anders macht

* **Catch-Blöcke** waren C++-Lambdas (`[&]`), die über der Wurfstelle laufen (damit `resume` dort weitermacht). In C ist jeder `try` mit Catch-Blöcken eine eigene
  Funktion `C_<funktion>_<n>(void* ctx, uint32_t ci, Value e)`; die Funktion, zu der er gehört, hält die Variablen, die ihre Catch-Blöcke benutzen, in einem
  **Frame** (`struct FR_<funktion>`: die Handler, die Stackplätze der Catch-Blöcke und von Parametern, Stackplätzen, Locals und Besitzlisten nur die, die im Code der
  Catch-Funktionen vorkommen), `Handler.ctx` zeigt darauf. Alles andere bleibt eine gewöhnliche Variable, die der C-Compiler in einem Register halten kann. Der Code behält seine Namen: ein Makro je
  Variable macht aus `s0` ein `(FR->s0)`, in der Funktion und in ihren Catch-Funktionen (danach `#undef`). Funktionen ohne Catch-Block bleiben, wie sie waren.
* **Die Argumentliste des eigenen Aufrufs** (`try x.Take...`): keine Hülle und kein Zähler - der Aufrufer setzt `g_argIn` direkt vor dem Aufruf, jede fire-Funktion übernimmt es beim Eintritt (siehe unten).
* **Statische Initialisierung** (Einheitentabelle, Ressourcen, Hooks) läuft in `fire_init()` vor `fire_main()`; Globals beginnen mit `FIRE_UNDEF_INIT`.
* Variadische Templates und `std::initializer_list` sind Compound Literals: `ownValueN(o, v, (OwnList* const[]){&OP, &O3}, 2)`, `internTArgsN(...)`. Die Tests
  generischer Parameter bei der Überladungswahl sind kleine Funktionen `ovg_N(value, owner)` statt sofort aufgerufener Lambdas.
* Kein `namespace`, kein `nullptr`, kein `std::`, keine Referenzen (`timeObjTicks(v, &ticks)`), `fire_char16` statt `char16_t`, `objFields(o)` statt `o->fields()`.

### Wie der Bytecode übersetzt wird

* **Der Operandenstack verschwindet.** Seine Tiefe ist an jeder Instruktion bekannt (der Generator verfolgt sie über alle Wege und
  verlangt, dass sie sich an Zusammenflüssen deckt). Stackplatz `k` ist die C++-Variable `s{k}`; der Compiler macht daraus Register.
* **Scopes verschwinden, solange sie nur Werte halten.** Die Scope-Kette ist statisch bekannt. Eine lokale Variable ist eine
  C++-Variable (`B{scope}_{slot}`, Parameter `P{slot}`, Globale `G{slot}`).
* **Sprünge werden `goto`**, jede Funktion eine C++-Funktion.
* **Der Generator lehnt ab, was er nicht kann** (`NativeNotSupportedException` mit dem Namen des Opcodes), er übersetzt nie
  mit anderer Semantik.

### Wie Objekte übersetzt werden

* **Klasse = Klassen-Id + Feldlayout** (Basisfelder zuerst, wie in der VM). Ein Objekt ist ein `fire::Obj` (Kopf mit Klassen-Id, Besitzer,
  Geschwisterliste und der Liste der eigenen Objekte) mit den Feldern als `Value` dahinter. Der Zugriff läuft über kleine erzeugte
  Hilfsfunktionen `gf_<feld>`/`sf_<feld>`: haben alle Klassen das Feld am selben Index (der Normalfall), ist es ein fester Index, sonst
  entscheidet die Klassen-Id.
* **Methodenaufruf** über eine erzeugte Weiche je (Name, Argumentzahl): die Klassen des Programms sind bekannt (geschlossene Welt), die
  Weiche wählt nach Klassen-Id; gibt es nur eine Implementierung, wird sie direkt aufgerufen und der Compiler bettet sie ein.
* **Ownership**: Jeder Scope, der Objekte besitzen kann (er erzeugt welche oder ruft etwas auf, das eines zurückgibt), bekommt eine lokale
  `OwnList`. `new` hängt das Objekt in die Liste des innersten Scopes, `field = new X()` in die Liste des Objekts. Beim Verlassen des
  Scopes und bei `return` werden die Listen von innen nach außen zerstört (Reihenfolge der Erzeugung, erst `destruct()`, dann die
  eigenen Objekte); ein zurückgegebenes Objekt, das dem verlassenen Scope gehörte, wandert zum Aufrufer (`transferOut`/`adopt`). Scopes ohne
  Objekte kosten nichts.
* Objekte werden beim Zerstören **freigegeben** - aber erst am Ende des **Zerstörungsstapels** (`DestroyBatch`: das Verlassen eines Scopes, ein `delete`, das Ende des Programms):
  alle Destruktoren eines Scopes sehen die Objekte des Scopes also noch (die Reihenfolge ist die der Erzeugung: der Destruktor eines Writers leert einen Stream, der schon
  zerstört ist). Arrays und Puffer ebenso (`destroyLeaf` zerstört sofort, was sie besitzen, ihre Elemente und ihr Speicher gehen mit dem Stapel: `g_zombies.few`/`more`, `leafFree`).
  Was während des Zerstörens in die Liste kommt (eine im Destruktor gefangene Ausnahme gehört dem Scope ihres Handlers und stirbt mit ihm, "Ausnahmen"), räumt `leaveSlow` danach ohne Destruktoren ab (`g_zombies.quiet`, wie die VM). Danach ist das Objekt **tot** (SPEC 2.3): sein Handle läuft ab, jede Benutzung wirft eine `DestroyedException` (ohne Ausnahmen im Programm: Programmende mit Meldung).
  Mit `-DFIRE_KEEP_DESTROYED` bleibt der Speicher stehen (Fehlersuche). Die Tests laufen unter AddressSanitizer/UBSan.

#### Tote Objekte, `return` und `Takes`

* **Handles.** Der `Value` eines Objekts trägt wie der eines Arrays den Platz seines Kopfs in einer Tabelle von Generationen (`unit` = Platz, `reserved` = Generation, `ObjV`). Am Ende des
  Stapels bekommt der Platz eine neue Generation (`slotRelease`), bevor der Speicher frei wird. Die erzeugten Zugriffe (`gf_`/`sf_`/`fp_`, der Methoden-Verteiler) prüfen das Handle
  (`leafAlive`: eine Ladung und ein Vergleich) und melden sonst `destroyedError`; das Programm prüft danach das Unwinding, wenn es Ausnahmen benutzt. Mit `#performance` (`FIRE_UNCHECKED`)
  gibt es keine Tabelle und keine Prüfung. Objekte werden **nicht** gezählt - der Besitzer entscheidet, das Handle erkennt, was nicht mehr da ist.
* **`return` nimmt den Baum mit** (`transferTree`): gehört der zurückgegebene Wert einem der Scopes, die verlassen werden (auch über Objekte hinweg, die gleich mit ihnen sterben), wird er ausgehängt
  (er reist, `adopt` des Aufrufers übernimmt ihn) und `moveReachable` geht durch alles, was an ihm hängt: was ebenfalls diesen Scopes gehört, wandert zu dem Objekt, das darauf zeigt
  (`carrierOf`: das Objekt; bei einem Array der Owner des Arrays, wenn der ein Objekt ist, sonst das Array selbst über seine Teileliste `parts`). Jeder Knoten wird einmal besucht (Flag `F_VISIT`),
  was unter sich selbst landen würde, bleibt. Der Generator übergibt die Listen der verlassenen Scopes als Feld (`T_`).
* **`Takes`** (`TakeLocal`, `TakeUpwards`, `TakeGlobal`, `TakeTo` mit einem `Takes`-Wert als letztem Argument): `ownMethodT` setzt erst den Owner wie bisher, dann `moveReachable` mit dem Modus
  (`TK_THIS` nichts weiter, `TK_CHILDREN` die unmittelbaren Mitglieder, `TK_LOCALS` wie `return` mit den Listen der offenen Scopes der Funktion, `TK_ALL` alles Erreichbare). Über den Methoden-Verteiler
  (eine Klasse deklariert selbst ein `Take...`) legt die Aufrufstelle die Scopes des Aufrufers vorher in `g_scopeLists`/`g_scopeCount`; der eingebaute Rückfall im Verteiler liest sie, `Takes.Locals` findet also dasselbe wie ohne Verteiler.
* **`Takes.Children` und `IEnumerable`**: nimmt ein Objekt, das `IEnumerable` implementiert, seine Items über den Enumerator mit, erzeugt der Generator `fire_enumerateItems` (GetEnumerator, MoveNext, GetCurrent über die Verteiler)
  und setzt `g_enumerateItems`; `moveReachable` benutzt sie statt der Felder. Ein Array nimmt seine Elemente mit.
* **`take x`** (SPEC 2.2): als Argument `bits == 5` im `CopyArgs`-Präfix: `takeArg` (nimmt den Wert aus seiner Liste und hängt ihn in die Argumentliste `AL` des Aufrufs, danach wie `f(g())` `finishArgs`); der Opcode `TakeCheck` ist nativ nur ein Marker
  (`takeAlive` im Aufruf wirft die DestroyedException). Zuweisungen: `TakeToScope` (`takeToList` auf die Liste des Scopes der Variablen, `g_globalOwn` für Globale), `TakeToObject`/`TakeToArray` (`takeToHolder`: Objekt über `takeToObject`, Array über seine Teileliste).
  Ein Besitzer zerstört zuerst seine Objekte (in Erzeugungsreihenfolge), dann seine Arrays und Puffer - wie die VM (`destroyList`).
* **`try x.Take...(...)`** (`ownMethodTry`): der Compiler macht daraus einen Aufruf von `tryTake...`; verschoben wird nur, wenn das Ding einem Scope des laufenden Aufrufs (die Listen der offenen Scopes), dem
  aktuellen Objekt (`self`) oder dem Argument-Besitz des eigenen Aufrufs gehört: das Ergebnis eines weitergereichten Aufrufs `f(g())` und `f(take x)` reisen in der Argumentliste `AL` des Aufrufs (`AL_MARK`). Damit der
  Aufgerufene seine eigene Liste erkennt (nur wenn das Programm ein `try x.Take...` enthält): der Aufrufer setzt `g_argIn = &AL` als letztes vor dem Aufruf (nach `ArgsBefore`; die Funktionen von
  Standardwerten, die dazwischen laufen, setzen es danach wieder: `KeepArgIn`), jede fire-Funktion nimmt es beim Eintritt (`OwnList* const MYARGS = g_argIn;` nur in einer Funktion mit `try x.Take...`) und setzt
  es auf NULL - eine Funktion, die sie ohne Argumentliste aufruft, findet also keine; `finishArgs` setzt es nach dem Aufruf zurück (ein Aufgerufener, der keine fire-Funktion war). Eigen ist nur `MYARGS` -
  wie in der VM, wo das Argument nur dem Scope des Aufrufs gehört, nicht einem tieferen Aufgerufenen. Das Ergebnis ist `Bool`. (Früher zählte jede Funktion dafür die Aufruftiefe in einer Hülle `fN` um `fN_b` -
  das schaltete in jedem Programm mit Collections, deren Prelude `try value.TakeTo(this)` benutzt, die C-Schnittstellen ab; auf dos16 kostete die Hülle rund 100 Byte je Funktion.)
* **`try take x`** (SPEC 2.2): dieselben Stellen wie `take x` (Argument: Bit-Wert 8 im `CopyArgs`-Präfix, Zuweisungen: `TryTakeToScope`/`TryTakeToObject`/`TryTakeToArray`), der Generator setzt die Übergabe
  (`takeArg`, `takeToList`, `takeToHolder`) unter `if (tryTakeOwned(wert, TL_, n, self, MYARGS))` - dieselbe Prüfung wie `try x.Take...` (`ownedByCall`: die Listen der offenen Scopes und ihrer Temporären,
  der eigene Argument-Besitz `MYARGS`, `self`). Eine Funktion mit `try take` nimmt deshalb wie eine mit `try x.Take...` `g_argIn` beim Eintritt. `try delete x` (`tryDeleteValue`)
  ebenso; `self` ist in einem Lambda das Objekt, an das es mit `on` gebunden ist (`fgCallerInstance`).
* Ein Array kann Objekte (und Arrays) besitzen, die `return`/`Takes` mitnehmen - nativ über seine Teileliste (`parts`), in der VM als `IOwner` (`ScriptArray`): sie sterben mit dem Array, auch wenn es weitergegeben wird.

### Speicher: Besitz für Objekte, Arrays und Puffer, Zähler für Strings und Lambdas

* **Objekte, Arrays und Puffer haben genau einen Besitzer** (SPEC 2, 2.5) und werden mit ihm zerstört: sie hängen in derselben `OwnList` (gemeinsamer
  Kopf `fire::Owned`: Vorgänger, Nachfolger, Besitzer, Art). `new int[n]`, Literale und `new byte[n]` kommen in die Liste des innersten Scopes, direkt einem
  Feld zugewiesen (`OwnValue`) in die des Objekts; `return` gibt sie an den Aufrufer weiter (`transferOut`/`adopt`), `x.TakeLocal()`, `TakeUpwards`, `TakeGlobal`,
  `TakeTo(obj)` und `delete x` sind kleine Laufzeitfunktionen (`ownMethod`, `deleteValue`). Die inneren Arrays von `new int[3][4]` und `[[1, 2], [3]]` hängen in
  der Teileliste (`parts`) des äußeren. Es gibt **keine Zähler** für diese Werte.
* **Zuweisung nach oben, Aufrufergebnisse** (SPEC 2.1): `HoistValue` wird zu `hoistFrom(v, &innerer_Scope, &Funktions_Scope)` für jeden inneren Scope der Funktion
  (nur was dem inneren Scope gehört, wandert). `OwnValue` ist bedingt: `ownValue(objekt, v, &Scope1, &Scope2, ...)` gibt den Wert nur dem Objekt, wenn er niemandem oder
  einem Scope dieser Funktion gehört. `f(g())`: der Rückgabewert von `g` reist in der Argumentliste `AL` des Aufrufs (`reownArg`), nach dem Aufruf zerstört `finishArgs`
  was die aufgerufene Funktion nicht behalten hat. Die VM verhält sich genauso: der Wert gehört dem Aufruf (`Scope.AddArgument`) und stirbt als letztes, nach allem, was die aufgerufene Funktion selbst angelegt hat.
  Die Argumente zählen zu den Scopes des Aufrufs (SPEC 2.3): gibt der Aufgerufene etwas zurück, das `AL` gehört - direkt oder über Objekte darin, ein Element
  der Liste aus `BoxNamed(Boxes(), n)`, ein Feld eines Argument-Objekts -, nimmt `finishArgs` es aus `AL` (`scopeListOf(o) == AL`: `ownUnlink`), der Aufrufer
  übernimmt es (`adopt`) samt dem, was daran hängt und noch `AL` gehört (`fire_carryFromArgs`); erst dann stirbt der Rest. Das `transferTree` des
  Aufgerufenen sieht `AL` nicht (die Liste liegt beim Aufrufer); die VM hält solche Argumente im Basis-Scope des Aufgerufenen, dort sieht es `vmReturn`.
* **Handle-Tabelle gegen hängende Referenzen.** Ein zerstörtes Array darf nicht mehr benutzt werden (SPEC 2.5). In den geprüften Modi trägt der `Value` eines
  Arrays/Puffers den Platz seines Kopfs in einer Tabelle von Generationen (`unit` = Platz, `reserved` = Generation); beim Zerstören bekommt der Platz eine neue
  Generation, jeder Zugriff vergleicht (`leafAlive`: eine Ladung und ein Vergleich) und meldet sonst die fangbare `DestroyedException`, bevor freigegebener
  Speicher berührt wird. Mit `#performance` definiert der Generator `FIRE_UNCHECKED`: keine Tabelle, keine Prüfung (undefiniert, wie in der VM-Doku).
  **Objekte** haben dasselbe Handle (siehe oben).
* **`new T[n]`** mit einem Typparameter `T` (das innere Array von `List<T>`): `OpCode.TypeArrayOfParam` typisiert es nach dem Typargument, das läuft -
  `int`, `float`, `bool`, `char` ohne Einheit werden ein gepacktes Array (`TArg.arrElem`, in der VM `DeclaredType.TypedElementOf`), alles andere bleibt
  ein Array von Werten. `List<int>` hält seine Zahlen also roh (8 bzw. mit `#intwidth 32` 4 Byte statt 16 je Element), `Dictionary`/`HashSet` ihre
  Schlüssel und Werte ebenso (ihre Tabelle ist `__HashTable<K, V>`; `HashSet<T>` ist `__HashTable<T, any>`), dazu Hashes, Ketten und Buckets als `int a[]`,
  die Merker `live` als `bool a[]` (ein Hash hat 30 Bit, damit er auch mit `#intwidth 32` ins Array passt). Folgt `TypeArrayOfParam` direkt auf `NewArray`,
  legt der Generator das gepackte Array gleich an (`newTypedArray`, wie bei `int a[] = new int[n]`) statt erst ein Array von Werten umzuwandeln - das
  hätte die 16 Byte je Element zusätzlich zu den gepackten Zahlen behalten. Gemessen (200 000 Einträge `Dictionary<int, int>`, 1,5 Mio. Abfragen,
  `HashSet<int>`): 18 statt 39 MB, etwas schneller.
  Ebenso ein `new int[n]`, auch wo keine Deklaration folgt (`any a = new int[n]`, ein Argument, eine Rückgabe): `NewArray` + `TypeArray` der Art (int, float, bool, char ohne Breite und Einheit) wird
  `newTypedArray` - das gepackte Array von Anfang an, mit seinem Elementtyp fürs Leben (Entscheidung vom 13.12.2026: eine Deklaration typisiert ein Array nicht um, `int[8] b[] = a` für ein `new int[n]` ist
  ein Fehler; es gibt keinen Zustand "offen" mehr, `Arr.open`, `arrRetypeOpen` und `AE_OpenFlag` sind entfernt, SPEC 8.4.2).
* **Typisierte Arrays im Generator** (Ebene 2, Stufe 1): `TypeArray` lässt nur ein Array oder `undefined` durch (VM und Runtime: "An array of int is
  declared here, not String."). Danach kennt der Generator den Wert als `KindArr` (sein Element als "unit"; nach `newTypedArray` sicher ein Array, nach
  `TypeArray` ein Array oder `undefined`) - auch über Variablen, deren Speicherungen alle so typisiert sind (`int b[] = this.buckets`). Mit der Richtung
  `speed` liest er ein Element von `int`/`float`/`bool` an Ort und Stelle (`arrPackedAt` mit festem Element: eine Ladung) und kennt dessen Art (oder
  `undefined`, das die geschützten Schnellwege der Arithmetik prüfen), schreibt ein `int`/`bool` an Ort und Stelle (ohne Threads: `aset_g` betritt sonst
  einen Abschnitt) und liest `length` direkt; sonst, bei einem zerstörten Array, einem Index außerhalb oder `size`, der allgemeine Zugriff. Ein `TypeArray`
  auf einen Platz, der schon so typisiert ist, entfällt; sonst prüft `typeArray` eingebettet zuerst, ob das Array den Typ schon hat. **Felder:** ein Feld,
  das als typisiertes Array deklariert ist, trägt das in `FieldInfo.RequiredArray` (Element | Rang << 8; nicht `byte`/`word`); jeder Weg, es zu setzen,
  typisiert: der übersetzte (`TypeArray`), die allgemeinen Setter der VM (`GuardFieldArray`; solche Felder kommen nicht in den Inline-Cache) und der
  Runtime (`sf_`, `DirectSetField`, statische Felder; Reflection geht über `sf_`), JSON (VM `TypeArrayDeep`, nativ `JsonFieldInfo.arr`; nur ohne Einheit).
  Ein Feld ohne Einheit mit Rang 1, das in jeder Klasse gleich deklariert ist, liest der Generator deshalb als `KindArr` (`FieldType`). Der allgemeine
  Zweig des eingebetteten Lesens typisiert das Array vorher (`typeArray`): so ist die Art des Elements auch dann sicher, wenn ein Schreibweg es verpasst
  hätte. Gemessen (Dictionary-Benchmark wie oben): 4,34 -> 3,62 Mrd. Instruktionen mit typisierten Locals im Prelude, 3,08 mit den Feldern direkt;
  0,46 -> 0,31 s gegenüber dem Stand vor den typisierten Tabellen, 39 -> 18 MB.
* **Skalare (Ebene 2, Stufe 2a).** Der Generator führt im Typ eines Ints zwei Merkmale: `NarrowBit` - eine Zahl der Programmbreite (`wide` 0) und
  kein Wert eines Enums: eine Konstante der Programmbreite (ohne Enum), eine Rechnung auf solchen Zahlen (`+ - * % & | # << >>`), ein Element eines
  typisierten int-Arrays oder eines Bytepuffers, `length`, ein Schnitt auf eine Breite (`ConvertWidth`: `int[8]`, `int[16]`, `int[32]` bis zur
  Programmbreite, ein Byte); `CutBit` - von der Programmbreite, aber vielleicht ein Enum-Wert: ein `int`-Parameter oder -Feld (jeder Weg hinein schneidet).
  Zusammengeführt bleibt ein Merkmal nur, wo beide Seiten es haben. Ein Platz mit einer schmalen Zahl, einem float, einem bool eines Vergleichs oder
  einem `word` lebt dann in seinem **Schatten** (die **Einheit** ist statisch: sie steht im Typ, der Schatten hält die Zahl, ein Value entsteht als
  `Int(x, unit)`/`Float(x, unit)`; die Regeln des typisierten Rechnens: `+ - %` bei gleicher Einheit, `*` wenn eine Seite keine hat, `/` durch eine Zahl
  ohne Einheit, `+ -` zweier umrechenbarer Einheiten mit dem Faktor in die linke, Vergleiche bei gleicher Einheit, ein Byte und ein `word` lassen sie
  fallen; `x++` zählt in der Einheit von x - die Schrittweite bekommt sie -, `CheckUnit` auf eine Zahl, die die Einheit schon hat, lässt den Platz, wie er ist) (`s0_n` ein `FireInt`, `s0_f` ein `Real`, `s0_b` ein `bool`, `s0_w` ein
  `FireWord`; `Flow.Scalar`): Konstanten, Laden
  skalarer Variablen, die Rechnungen und Vergleiche (auch gegen einen `int`-Parameter, der `undefined` sein kann: dessen Art wird geprüft, sonst
  entscheidet der allgemeine Vergleich), `JumpIfFalse`, die verschmolzenen `JumpIfNot*`, `ConvertWidth` und das Lesen aus Puffern arbeiten in C.
  Floats rechnen in `Real` (ein Cast rundet auf den float des Programms, wie `Float(...)`; mit Ints gemischt wird der Int umgewandelt, `%` ist `fmod`),
  ordnende Vergleiche wie `compareNumeric` (`fire_cmpReal`: NaN liegt unter allem), `==`/`!=` wie `FIRE_CC_FEQ`; `float[32]` rundet wie `convertWidth`
  (`roundFloatToWidth`). Negation und `!` arbeiten auf den Schatten.
  `FireInt`/`FireUInt` haben die Programmbreite (32 oder 64 Bit) und laufen über wie `FIRE_INT_CUT`; die Schiebeoperationen rechnen wie `shl`/`shr`
  (`FIRE_SCALAR_SHL/SHR`: eine Verschiebung um die volle Breite ist in C undefiniert), Wörter laufen an ihrer Breite über. Jede allgemeine Benutzung
  eines Platzes (`S(k)`) macht ihn vorher zum Value, ebenso jede Operation, die Skalare nicht kennt, jeder Sprung und jeder Übergang in ein Sprungziel:
  an einem Sprungziel ist nie ein Platz skalar (die Zustände werden mit UND zusammengeführt). **Variablen**, deren jede Speicherung eine schmale Zahl
  (in ihrer Einheit; ein float, ein `word`) ist, sind C-Zahlen (kein Parameter, kein globaler, keine Variable eines Threads, nichts zeigt auf sie; in einer
  Funktion mit catch-Blöcken im Rahmen); `x += c` auf ihnen ist C. Nicht in Debug-Builds (der Debugger liest die Values) und nicht mit `#intwidth 16`.
  Gemessen auf dos16 (Open Watcom, `-Os`): eine Schleife `s = (s * 31 + i) % 1000003` mit `i < n` gegen den Parameter 1012 -> 334 Byte, eine
  Float-Schleife `a = a + x * x; x = x + 0.25` 1001 -> 351 Byte. Mit gcc `-O2` gleich schnell wie vorher (gcc hielt die Values schon in Registern).
  Ebenso in C: die **int-Division** zweier schmaler Ints (abgeschnitten, `x / -1` läuft über; durch 0 fragt sie die allgemeine nach der
  DivideByZeroException), **`^`** (zwei Ints: `intPower`, ein negativer Exponent geht zur allgemeinen; mit einem float oder als `PowerFloat`: `pow`),
  **`~`**, **`x!int`/`x!float`** (`fire_realToInt`: zur nächsten, bei Gleichstand zur geraden, gesättigt wie in der VM - NaN 0) und die
  **Funktionen von `Math`** auf C-Zahlen: `Abs`, `Sign`, `Min`, `Max`, `Clamp` (gleiche Art und Einheit; verglichen wie die fire-Rümpfe mit
  `fire_cmpReal`, `x < x - x` auch für NaN und -unendlich), `Round`/`Floor`/`Ceiling` (ein Int bleibt, wie er ist), `Sqrt`, `Sin` ... `Exp`,
  `Atan2` (ohne Einheit) - statt des Aufrufs der Funktion des Prelude (`MathIntrinsic`). `Math.PI`/`Math.E` und jedes `static readonly` mit
  Konstante sind Konstanten (`ConstantStatic`; der Typprüfer sieht sie als `defined`). `CopyArgs` (das Präfix eines Aufrufs) und `LoadThis` lassen
  die Schatten stehen; ein C-Rumpf wird auch mit `CopyArgs` direkt gerufen, wenn kein Argument `ref` oder `take` ist und `copy`/`flat` nur auf C-Zahl-Parametern stehen. Gemessen (gcc `-O2`, 20 Mio.
  Schritte mit `Sqrt`, `Abs(Sin)`, `Max`, `^`, `/`, `%`, `!int`): 2410 -> 290 ms.
  **Elemente typisierter Arrays** gehen den Weg eines Puffers: ein Element eines `defined`-Arrays (TU_DEFINED, nie undefined) wird mit einem
  Laden in den Schatten gelesen (`((Real*)ra_->typed->data)[i]`); eine C-Zahl wird an ihren Platz geschrieben, umgewandelt wie `arrElemConvert` (ein
  Int auf die Breite geschnitten, ein float gerundet - `float[16]`/`[8]` mit `roundFloatToWidth`), nur der Hinweis-Wert von `undefined` und ein
  zerstörtes, zu kurzes oder ausgepacktes Array gehen in `aset_g`; `ClaimToArray` einer Zahl entfällt (keine Liste je Runde mehr). Ein Value, der
  vielleicht undefined ist, wird auf seine Art geprüft und sonst ebenso gepackt gespeichert (float-Arrays auch). Gemessen (gcc `-O2`, je Element,
  1 Mio. Elemente): Füllen 26-31 -> 2-3 ns, über ein Feld 24-34 -> 2-4 ns, Kopie 25-29 -> 6 ns (defined: 3 ns), ein Bytepuffer 1 ns.
  **Arrays von Klassen, Interfaces, Records, `string` und Enums** (SPEC 8.4.2) bleiben Values (nicht gepackt): `typeArray` bekommt die
  Elementart E_CLASS mit TU_CLASS und im Feld `unit` den Index (ab 1) in eine Tabelle `g_arrClasses` (`kArrClasses`, neben den Enums erzeugt), die je
  Typ eine Prüfung (`acf_N`, der Ausdruck von `is` für den Typ), den Anzeigenamen der Meldungen und den Nullwert eines `defined`-Arrays (`acz_N`:
  `""`, der erste Wert des Enums, sonst undefined - dann nimmt es nur Arrays ohne undefined) hält. Zwei Arrays gelten als gleich typisiert, wenn der
  Index gleich ist. `new Dog[n]` mit TypeArray dahinter wird nicht zu `newTypedArray` zusammengefasst. Ein Typargument, das eine Klasse, ein
  Interface oder `string` ist, trägt seinen Index in `TArg.arrClass` (`T items[]`, `new T[n]`: `typeArrayOfArg`), ein JSON-Feld in
  `JsonFieldInfo.arrClass`; die Elemente von `any lambda<int> fs[]` prüft `acf_N` mit `v.kind == K_Lambda && lamOf(v)->nparams == n`. Der Generator
  kennt für ein Array einer Klasse oder eines Interface den Typ seiner Elemente (`ClassArrType`: KindArr, in der „Einheit“ ArrayElem.Class und ab
  Bit 8 der Objekttyp + 1): die Zugriffe bleiben die allgemeinen (`aget_g`), aber ein gelesenes Element ist „ein Objekt der Klasse oder undefined“ -
  Felder liest er am Platz, Methoden ruft er wie bei einem so deklarierten Feld.
* **Parameter und Rückgaben als C-Typen (Ebene 2, Stufe 2b).** Grundlage ist `defined` (SPEC 8.10b): ein `defined int`-Parameter ist nie `undefined` und
  kein Enum-Wert, eine `defined`-Rückgabe ebenso - das macht den Rumpf einer Methode skalar, ohne dass der Generator die Aufrufer kennen muss
  (`CppGenerator.CAbi.cs`). Eine Methode mit `defined int`-, `defined float`- oder `defined word`-Parametern oder mit einer `defined`-Rückgabe
  (auch `bool`), deren Rückgabewerte eine statische Art und Einheit haben, bekommt einen **C-Rumpf** `fN_c` mit diesen C-Typen (`FireInt`, `Real`,
  `FireWord`, `bool`; ein Parameter mit fester Einheit - `defined float : m` - hat sie statisch im Typ: an der Aufrufstelle geht ein Argument derselben
  Einheit direkt hinein, jedes andere wird erst umgerechnet wie vom `CheckUnit` des Prologs, `adaptUnit`, dann geprüft; eine offene Einheit, `: any`,
  `: any m`, bleibt ein Value): die C-Parameter sind Variablen, die C-Zahlen sind (`ScalarVarOf`; eine, in die der Rumpf etwas anderes speichert, wird am Anfang
  zum Value `Pi` aus `Pi_c`), ihr `GuardLocal` entfällt, ein `return` gibt die Zahl zurück (ein Ausstieg durch eine Ausnahme 0). `fN` bleibt die Funktion
  mit Values für alles Übrige (Dispatcher, Interfaces, Lambdas, Reflection, Überschreibungen): sie prüft die C-Parameter wie der Prolog (`guardKindNN`),
  ruft `fN_c` und packt das Ergebnis in einen Value. Ein **direkter Aufruf** (`CallStaticMethod`, `CallMethod` auf einem Objekt einer bekannten Klasse,
  deren Methode keine abgeleitete Klasse überschreibt) ruft `fN_c`: ein Argument, dessen Typ die Zahl beweist (eine schmale Zahl ohne Einheit, ein float,
  ein word), geht als C-Zahl hinein, jedes andere wird an der Aufrufstelle in seinen Schatten geprüft (dieselbe Ausnahme wie im Prolog, vor dem Aufruf);
  das Ergebnis landet im Schatten des Platzes. Die Skalare der Aufrufstelle bleiben dabei Skalare (die Operation materialisiert nur, was sie als Value
  braucht). Ein `GuardTop` einer `defined`-Rückgabe, deren Platz die Zahl schon beweist, erzeugt nichts. Ein **Getter** mit `defined`-Rückgabe hat auch
  einen: `obj.X` auf einem Objekt einer bekannten Klasse, deren Getter keine abgeleitete Klasse überschreibt (`DirectAccessor`), ruft `fN_c` und legt die
  Zahl in den Schatten des Platzes (`CAbiGetterCallee`; gemessen: eine Schleife mit Properties nativ 105 -> 33 ms, mit den Properties von scene3d
  62 -> 22 ms). Nicht für generische Methoden (Trampolin), Setter, Konstruktoren (versucht: weder schneller noch kleiner), Methoden mit `try` (der Rahmen hält Values), Module, Debug-Builds und `#intwidth 16`. Ob eine Methode eine C-Rückgabe hat, hängt am
  zusammengeführten Rückgabetyp: ändert er sich, läuft eine weitere Runde (`NoteCReturn`). **`trust x`** ist der Opcode `Trust` (in der VM nichts):
  im Release-Build wird ein Platz bekannter Art (ein `int`-Parameter, ein Feld, `CutBit`/nullbar) zur definierten Zahl (`NarrowBit`, ohne `NullableBit`) -
  ein `defined`-Parameter nimmt ihn ohne Prüfung (`(FireInt)s.i`: ein vertrautes `undefined` ist 0); einer unbekannter Art wird weiter geprüft.
  Gemessen (`Mix(a, b, c) = a * 31 + b * 7 + c` in einer Schleife mit `% 1000003`): dos16 (Open Watcom, `-Os`) 1476 -> 131 Byte Code für beide
  Methoden; x86-64 gcc `-Os` 6,27 -> 1,55 s, `-O2` gleich (gcc bettet die kleinen Funktionen dort ohnehin ein und entfernt die Values selbst).
* **Felder als C-Typen.** Ein Feld mit deklarierter Art (`int`, `float`, `bool`, `defined ...`) hält nur Zahlen und `undefined`: ein direktes Speichern
  (Objekt einer bekannten Klasse) ist ein C-Store ohne `retain`/`release`, und eine Zahl oder ein bool braucht kein `claimToHolder` - der Scope dafür keine
  Liste. Ein **`defined`-Feld mit statischer Einheit** (`defined int`, `defined float : m`, `defined bool`, `defined word`; `CppGenerator.CFields.cs`) hat Art
  und Einheit seines Slots fest, sobald sein Initialisierer (im Konstruktor) die Null gespeichert hat - JSON setzt sie für jedes solche Feld, auch eines,
  das nicht in JSON geht (die Zeilen hinter `njson` in `JsonFieldInfo`, ein Eintrag ohne Namen beendet die Tabelle). Danach liest und schreibt ein direkter
  Zugriff nur die Zahl: `.i`/`.f`/`.w` des Values, bei einer schmalen Hälfte deren Nutzlast (`nvGetI`/`nvPutI`, `nvGetF`/`nvPutF`) - direkt aus dem und in den
  Schatten, ohne Value dazwischen (GetField, SetField, SetFieldClaim, SetFieldOnThis halten die Skalare der Stelle). Konstruktoren und Initialisierer
  schreiben weiter Values, ebenso Objekte mit Sonden. Das Layout bleibt: Reflection, JSON, Kopien und der Debugger sehen die Values wie vorher.
  Gemessen auf dos16 (Watcom, `-Os`): eine Methode mit drei Feldänderungen (`x += dx`, `y += x % 7`, `len += 1cm`) 1588 -> 1063 Byte.
* **Gepackte Objekte.** Ein Feld, das in jeder Klasse, die es hat, `defined` ist und eine statische Art und Einheit hat (`CppGenerator.Packed.cs`:
  `RawType`), ist kein Value-Slot, sondern eine C-Zahl hinter den Slots des Objekts (`objRaw`, `Obj.nraw` Bytes; `nfields` und `nraw` teilen sich die
  32 Bit des früheren `nfields`): `FireInt`, `Real`, `FireWord`, ein Byte für ein bool, auf ihre Größe ausgerichtet, die Felder der Basisklasse zuerst
  (`RawLayoutOf`) - ein direkter Zugriff auf eine Basis kennt ihren Offset deshalb auch in abgeleiteten Objekten; haben alle Klassen, die das Objekt sein
  kann, gleich viele Slots, ist der Offset eine Konstante (sonst `objRaw`: `nfields * sizeof(Value)` zur Laufzeit). `newObjectR` legt sie mit Nullen an,
  `copyValue` (`flat`) und der tiefe Kopierer (`copy`) kopieren die Bytes. Die Feld-Helfer (`gf_`/`sf_`) gehen für solche Namen pro Klasse wie die einer
  Property. Wer die Felder eines Objekts ohne das Layout zu kennen liest, geht über ihre Plätze (`FirePlace`: Slot, schmale Hälfte oder gepackte C-Zahl;
  `placeGet`, `rawGet`/`rawSet`): JSON (`JsonFieldInfo.raw`/`rawOff`, `JsonClassInfo.nraw` für die Objekte, die es anlegt), der Debugger (`DbgClass.places`:
  `expand` zeigt die Felder in ihrer Reihenfolge, `set` geht über den Setter und liest den neuen Wert vom Platz), Reflection und Sonden über die
  Feld-Helfer, Threads über `syncFields` (`sync x` kopiert die Bytes zurück; `taking` über den tiefen Kopierer). Auch Debug-Builds packen (ohne
  Skalare: über die Value-Wege des Generators). **Module und Plugins** (Linkage `static`/`shared`, `--linkage plugin`): jedes Modul legt eine Klasse aus,
  die es kennt - auch eine Basis aus einer anderen Bibliothek -, deshalb entscheidet dort allein die Deklaration des Felds (`RawTypeAt`: `defined`, eine
  statische Art und Einheit), die jedes Modul aus der Schnittstelle der Klasse gleich sieht; ein Modul kennt nicht alle abgeleiteten Klassen (ein Plugin
  kann ableiten), der Offset kommt deshalb immer über `objRaw` (die Slots des Objekts zur Laufzeit). Die Tabellen der Mitglieder (`FireField.index`) nennen
  den Slot, -1 für ein gepacktes Feld (es geht über seine get/set-Funktionen des Moduls). Ob gepackt wird, hängt nur an den Deklarationen, nicht daran, was der
  Code mit dem Feld tut. **Die Adresse eines `defined`-Felds** (`&obj.n`, ein `ref`-Argument) ist ein Zeiger eigener Art, `K_PtrField`: seine Nutzlast ist
  die Adresse der Zahl (die gepackte C-Zahl oder der Value-Slot), `unit` die Nummer eines Deskriptors des Felds (`FireFieldPtr`: Name, wie es liegt, seine
  Deklaration, die Einheit; jedes Modul legt seine statisch an, die Runtime nummeriert sie beim ersten Gebrauch - unter der GIL, ohne sie unter `g_registryM` - in `g_fieldPtrs`),
  `reserved` der Versatz der Zeigerarithmetik. `ptrWrite` rechnet in die Einheit des Felds um und prüft wie eine Zuweisung (`guardKindNN`); eine
  `extern`-Funktion bekommt die Zahl in ihrem Puffer und schreibt sie über den Zeiger zurück. Deshalb behält ein `defined`-Feld, dessen Adresse
  genommen wird, auch seinen statischen Typ (`FieldType`). Die VM prüft dasselbe (`TryWritePointer` bei einem `FieldPointerTarget` eines `defined`-Felds).
  Gemessen: 300 000 Objekte mit drei `defined int` und einem `defined bool` 45 -> 35 MB (64 Bit), 35 -> 31 MB (`#intwidth 32`, dort waren die schmalen
  Felder schon kompakt); der Code bleibt gleich groß (dos16: 1063 -> 1096 Byte für die Methode mit drei Feldänderungen).
* **Der Objektkopf.** Was die meisten Objekte nie brauchen - die Liste dessen, was ein Objekt besitzt, und seine Typargumente - liegt in einem Block
  `ObjExt`, den `objExt` erst anlegt, wenn das Objekt etwas besitzt oder Typargumente bekommt (`objOwned`, `objSetTArgs`; gelesen mit `objTArgs`). Der
  Kopf eines Objekts (`Obj`, mit dem `Owned` aller Werte mit Besitzer) ist damit 48 statt 56 Byte (64 Bit) und 32 statt 40 Byte (16 und 32 Bit).
* **Der Speicher kleiner Objekte** (`objMemAlloc`/`objMemFree`, `FIRE_OBJ_POOL`): ohne fire-Threads, auf den gehosteten Zielen (Linux, macOS, Windows,
  FreeBSD) und ohne Sanitizer kommt ein Objekt bis 256 Byte aus einem Pool - eine Freiliste je Vielfachem von 8 Byte, nachgefüllt aus Blöcken der
  C-Bibliothek von 16 KB bis 1 MB, die nie zurückgegeben werden (ein freigegebenes Objekt ist das nächste seiner Größe; der Rest eines Blocks geht in die
  Listen). malloc legte 8 Byte eigene Verwaltung dazu und rundete auf 16: ein Punkt aus zwei gepackten `int` (48 Byte Kopf + 16) belegte 80 Byte, jetzt 64.
  Mit Threads (ein Objekt kann auf einem anderen Thread sterben als dem, der es anlegte), unter ASan/TSan (sie sähen die Wiederverwendung nicht; die
  Testfälle laufen dort mit malloc, `FIRE_TEST_SANITIZE=0` prüft den Pool) und auf den kleinen Zielen bleibt malloc; `FIRE_NO_OBJ_POOL` schaltet ihn ab.
  Die Größe beim Freigeben ist `objMemSize` (Kopf, `nraw`, `nfields`) - sie ändert sich im Leben eines Objekts nicht.
* **Was erst beim Gebrauch Speicher wird.** Ein Puffer (`allocBufOf`) kommt mit `calloc` (`dataAllocZero`): ein großer Block kommt vom System schon
  mit Nullen, seine Seiten zählen erst, wenn etwas hineingeschrieben wird - der Puffer eines `StringBuilder` (verdoppelt, wenn er voll ist) belegt nur so
  viel, wie sein Text lang ist. Ebenso die Slot-Tabelle (ohne Threads, `slotGrow`): `realloc` ohne `memset`, ein Eintrag wird geschrieben, wenn sein Slot zum
  ersten Mal vergeben wird (`slotInTable` vergleicht deshalb mit `count`). Die `List` der Prelude wächst um die Hälfte (`Grow`, VM und nativ: 1,5 statt
  2 - höchstens die Hälfte bleibt ungenutzt, beim Umkopieren leben 2,5 statt 3 Längen) und kopiert ihre Values mit `__array_copy` in einem Zug
  (`fire_arrayCopy`: zwei Arrays von Values gleicher Art, was `arraySet` je Element täte, ohne dessen Prüfungen). Gemessen (5 Mio. `Point` mit zwei
  `defined int` in einer `List<Point>`, 64 Bit, PERFORMANCE): 514 -> 384 MB, 1,24 -> 0,97 s; 5 Mio. `sb.Append(i)` (33,9 Mio. Zeichen): 195 -> 131 MB,
  0,37 -> 0,27 s.
* **Typisierte Arrays werden gepackt** (SPEC 8.4.2): ein Array in einer Deklaration mit Elementtyp (`int a[]`, `int[8] a[]`, `float[32] a[]`, `bool`,
  `char`; eine `byte`-Deklaration hält dagegen einen Puffer: `OpCode.TypeArray` mit `byte` wird `typeBuffer(...)`, das Array wird durch einen neuen Puffer
  mit seinen Elementen ersetzt - `bufFromArray`, in der VM `BufferFromArrayValue`; `byte a[n]` ist gleich `newBuffer`) bekommt einen `ArrTyped` (`Arr::typed`, sonst null): Elementtyp (`E_I8` ..., dieselben Nummern wie `Values.ArrayElem` der VM), Einheit
  und die Daten - eine C-Zahl pro Element statt eines `Value`. `undefined` ist ein Merker (ein selten benutzter Wert des Typs: `INT8_MIN`, ein NaN mit
  festem Payload, `0xFF`, `0xFFFF`, bei `bool` die 2); nur wenn er als echte Zahl gespeichert wird, setzt das ein Bit in `real` (dann angelegt). Gelesen wird
  die Maske also nur, wenn der Merker gefunden wird (`arrPackedGet`). `OpCode.TypeArray` wird `typeArray(...)` (wandelt die Elemente um und packt);
  steht es direkt hinter `NewArray`, entsteht das Array gleich gepackt in einem Block (`newTypedArray`). `arraySet` wandelt um (Abschneiden, Runden,
  Einheit, sonst die Ausnahme) und liefert den gespeicherten Wert, der auch das Ergebnis der Zuweisung ist. Wer die `Value`s braucht (`arrItems`: die
  Natives der Packages, JSON, `ref a[i]`), entpackt das Array einmal (`arrUnpack`); der Typ bleibt und wird weiter durchgesetzt (auch beim Schreiben
  über einen Zeiger, dafür kennen Zeiger in Arrays ihr Array über die Slot-Tabelle, `FIRE_ELEMPTRS`). `copy`, `taking` und `sync` kopieren die Zahlen
  (`arrCopyTyped`).
* **Strings und Lambdas werden gezählt** (sie werden frei weitergegeben: `var t = s`, in Feldern und Arrays gespeichert, zurückgegeben):
  * **Speicherorte halten einen Zähler**: Variablen, Parameter, Felder, Array-Elemente und statische Felder (`retain` beim Speichern, `release` beim
    Überschreiben, beim Verlassen des Scopes und beim Zerstören des Objekts/Arrays). Stack-Zwischenwerte halten nichts - bis auf einen Fall:
    ein Wert, der ohne Zähler aus einem Ort gelesen wurde, den anderer Code ersetzen kann (globale Variable - auch eine des Hauptprogramms -,
    statisches Feld, Feld, Element, Variable hinter einem Zeiger: `Flow.Borrowed`), und der unter den Operanden eines Aufrufs, Konstruktors oder
    Natives wartet (`U.Pair(G.name, U.Change())`, `this.name + this.Change()`, ein Job am sicheren Punkt im Aufgerufenen), bekommt vor diesem
    Aufruf einen Zähler des Pools (`holdTemp`) - sonst gäbe das Ersetzen des Ortes ihn frei, während er noch gebraucht wird. Die Argumente eines
    Aufrufs hält der Aufgerufene selbst (`retain` seiner Parameter am Eintritt). Objekte, Arrays und Puffer brauchen das nicht: ein ersetztes ist
    zerstört, und der Griff sagt es (Generation, DestroyedException). Code, der nur Lokale liest, bleibt unverändert.
  * **Frische Werte** (Verkettung, Methoden von `string`, ...) kommen mit Zähler 1 in den **temporären Pool**; jeder Scope merkt sich dessen
    Höhe beim Eintritt und gibt beim Verlassen alles darüber frei. Ein Zwischenwert lebt also bis zum Ende seines Scopes.
  * **`return`** hält den Rückgabewert mit einem Zähler fest, der Aufrufer übernimmt ihn in seinen Pool (`adopt`).
  * **Konstanten** liegen statisch und sind unsterblich (nie gezählt).
  * Der Pool ist ein einfaches Array statt einer verketteten Liste: derselbe Wert darf mehrfach darin stehen (ein Fehler dieser Art wurde
    durch AddressSanitizer gefunden).
* **"Kann eine Referenz sein"** leitet der Generator für jede Variable und jeden Stack-Platz ab (Konstanten, Zahlenrechnung und Vergleiche sind
  es nie; Parameter, Aufrufergebnisse, Feld- und Array-Lesungen schon). Nur dann entstehen `retain`/`release` (für Strings und Lambdas) und das stringfähige
  `addR` statt `add`. Reine Zahlenschleifen sind deshalb so schnell wie zuvor.
* `TakeUpwards` braucht den Elternscope: nutzt ein Programm die Methode, bekommt jeder Scope eine Liste und kennt seinen Eltern (`OwnList::parent`; ein
  Funktions-Scope hat den globalen Scope als Eltern, wie in der VM).

Bekannte Abweichungen zur VM: Unicode-Klassifizierung und Groß-/Kleinschreibung nur für Basic Latin, Latin-1, Griechisch und Kyrillisch
(`char.IsDigit` nur ASCII-Ziffern). Zahlenformate: `X`, `D`, `B`, `F`, `E` wie in der VM (jedes andere ist dort ein Laufzeitfehler, nativ ein Fehler beim Erzeugen).

### Breite von `int` und Größe eines Werts (`#intwidth 32`, SPEC 8.2.2)

* Ein Wert (`Value`) hat auf jedem Ziel 16 Byte: Kopf (`kind`, `wide`, `reserved`, `unit`) und 64 Bit Nutzlast (`int64_t i`, `Real f`, Zeiger,
  `uint64_t w`). Er hält alles, was eine Variable vom Typ `any` halten kann - auch ein `int[64]` auf einem Ziel mit `#intwidth 32`/`16`
  (docs/spec/TYPES.md: der Typ einer Variablen steht fest; schmal gespeichert wird, was statisch schmal ist, s. "Schmale Felder").
  Das frühere 8-Byte-Format (`FIRE_COMPACT`, Slot statt Zeiger, gezählte Zeiger-Kästen `PtrBox`) gibt es nicht mehr: Objekte, Arrays und Puffer
  tragen ihre Adresse im Wert, Slot und Generation im Kopf; ein Zeiger in ein Array ist ein Wert ohne Kasten.
* `FIRE_INT32` (bei `#intwidth 32`) / `FIRE_INT16`: jeder Int wird beim Erzeugen auf die Programmbreite geschnitten (`FIRE_INT_CUT`; `Int(v)`),
  wie die VM (`Value.Ints32`). `wide` (0, 32, 64) ist `Value._wide` der VM: ein Int einer ausdrücklich breiteren Deklaration (`int[64]`,
  `int[32]` bei `#intwidth 16`) behält seine Breite; eine Operation mit so einem Operanden rechnet in der größeren Breite (`IntOp`/`IntOp1`,
  `FIRE_W2`; die typisierten Schnellwege des Generators ebenso), `convertWidth` setzt sie, ein Literal für so eine Deklaration ist `IntW(..., 64)`.
  Ein Int aus dem C eines Pakets, der nicht in die Programmbreite passt, behält seine 64 Bit (`IntNative`, `Value.MakeNativeInt`): der Generator
  schaltet `FIRE_INT_U`/`FIRE_INT_1` rund um jeden Paket-Quelltext um (`PackageNativeText`), sodass `Int(...)` dort native Ints macht.
  Eine Deklaration `int` (ohne Breite) hält den Int des Programms: ein breiterer Wert wird beim Hineinschreiben geschnitten (`intProgram`,
  in der VM `DeclaredKind.CutsWide` über das Bit `KeepsWidthBit` von `int[32]`/`int[64]`); der Typprüfer verlangt seit TYPING Phase 3 dafür einen Cast (`TC001`; eine Verbundzuweisung schneidet mit der Warnung `TC021`).
* **Schmale Felder** (`nvGet`/`nvSet`, `NValue`): ein Feld, das `int` (bei `#intwidth 32`/`16`), `float` (bei `#floatwidth 32`) oder `bool`
  deklariert ist, hält nur eine Zahl bzw. einen bool dieser Art oder `undefined` - 8 Byte reichen (Art, Einheit mit 16 Bit, 32 Bit Nutzlast).
  Zwei solche Felder teilen sich den Slot eines Werts (`CppGenerator.LayoutOf`: in der Reihenfolge der Felder, die einer Basisklasse zuerst und
  gleich; eine freie Hälfte am Ende der Basisklasse nimmt das nächste schmale Feld der abgeleiteten). Hälfte 0 liegt über dem Kopf des Slots,
  der sich deshalb wie eine Zahl liest - jeder generische Gang über die Felder (Freigeben, Besitz, Kopie) sieht einen Wert ohne Referenz;
  Hälfte 1 liegt über der Nutzlast, ihre Art ist mit `K_Undefined` verXORt (Nullen sind `undefined`). Ein Feldname ist schmal, wenn er es
  in jeder Klasse ist, die ihn hat, und seine Adresse nirgends genommen wird. Vorerst aus bei Threads, Debug-Builds, getrennter
  Übersetzung und Plugins (dort liest die Runtime Felder per Index ohne das Layout). Probes schalten sie nicht ab: jeder direkte Schreibzugriff
  (DirectSetField, ein typisiertes C-Feld - CppGenerator.CFields.cs -, ein direkt aufgerufener Setter, ProbedSetter) prüft zuerst das Flag 2 des
  Objekts und nimmt nur dann den Feld-Helfer `sf_`, der `probedSet` ruft (die Hälfte liest `gfp_` über FieldRead); ein Objekt ohne Probes schreibt
  direkt. Geprüft wird nur, was eine Probe erreichen kann (MayBeProbed): die Ziele der `probe`-Anweisungen - Klasse des Objekts, soweit bekannt, und
  Mitglied, `obj.*` alle, eine berechnete Property auch die Felder, die ihr Getter liest - auf verwandte Klassen; `Reflect.Probe` (ein Name zur
  Laufzeit), Module, Plugins und Bibliotheken machen alles prüfbar. Jeder andere Schreibzugriff schreibt ohne Test, und `self` gilt danach weiter als
  lebendig (nach einem prüfbaren nicht: ein Handler könnte es zerstören). Reflection liest und schreibt über die Feld-Helfer
  (`gf_`/`sf_`, sie kennen das Layout), JSON über seine Feldtabelle, die je Feld die Hälfte trägt (`JsonFieldInfo.half`, auch für das `count`
  von List/JsonObject: `JsonSpecial`) - beide schalten die schmalen Felder nicht ab. Ebenso bleibt das Wissen über Felder `byte data[]`/
  `word w[]` (ein Puffer) und `T items[]` (ein Array des Elements des Typarguments): JSON liest dafür Puffer (die Bytes geprüft), `Reflect.Set`
  wandelt wie eine übersetzte Zuweisung (`rf_set`: ein Array wird ein Puffer des Objekts, anderes eine ArgumentException; VM: SetFieldSlowCore). Getypte Arrays sind ohnehin roh (Ebene 3),
  Arrays von `any` bleiben 16 Byte je Element.

### Regeln für die Runtime (gelernt)

* **Alle Funktionen nehmen `Value` per Wert**, nie per Referenz, und die Fehlerpfade nur die Operandenarten. Eine Referenz auf eine
  Variable, die an einen nicht eingebetteten Aufruf geht, lässt die Variable "entkommen": der Compiler hält sie dann - und weil der
  Generator die Stack-Variablen wiederverwendet, *alle* - im Speicher statt in Registern. Das allein kostete Faktor 5-10.
* Kein C++-`throw`, kein RTTI (ESP32-Toolchains schalten beides oft ab). Ausnahmen der Sprache laufen über einen eigenen Mechanismus
  (siehe "Ausnahmen"); Fehler der Runtime, die die VM nicht als Ausnahme meldet, beenden das Programm mit Exitcode 1.
* Reines C++17, `std::to_chars` für die Zahlenausgabe (kürzeste Darstellung wie .NET).

## Ausnahmen

`throw` rollt den Stack nicht selbst ab. Der Handler-Stack (`g_handlers`, eine verkettete Liste von `Handler`-Objekten in den Frames der
Funktionen mit `try`) wird von oben durchsucht:

* **Passender `catch`**: sein Block läuft *auf* dem Stack der Wurfstelle (ein Aufruf in die Funktion, die den `try` besitzt). Die Frames der
  Wurfstelle leben also noch, und `e.resume(wert)` kann dort weitermachen: das `throw` liefert `wert`. Dafür ist jeder `try` mit `catch` ein
  C++-Lambda (`C{n}`), das die Variablen der Funktion per Referenz sieht. Seine eigenen Operanden-Slots heißen `c{n}_{k}`, damit sie die der
  Wurfstelle nicht überschreiben.
* **Kein passender `catch`** (oder nur ein `finally`): die Frames oberhalb werden über ein Statusflag abgerollt (`g_unwind`): jede erzeugte
  Funktion prüft es nach einem Aufruf, der werfen kann (`FIRE_UW(U..)`, fire_rt.h: `if (FIRE_UNLIKELY(g_unwind.active)) goto U..`), verlässt ihre Scopes
  (Destruktoren laufen) und kehrt zurück.
  In der Funktion des `try` führt der Weg zur **Landestelle** (`LAND{n}`), die das `finally` ausführt und weiterwirft.
* **Ein `catch`-Block endet** mit `exitJump` (Sprung hinter den `try`, `break`/`continue` aus dem Block, Sprung ins `finally`) oder `exitReturn`
  (`return` im `catch`): das Lambda kehrt zurück, die Frames der Wurfstelle rollen sich ab (erst jetzt laufen ihre Destruktoren, wie in der VM
  nach `ClearPendingResume`), und die Landestelle der Funktion macht dort weiter. Operanden, die der Sprung mitnimmt (der Abschluss eines `finally`),
  reisen in `g_unwind.regs`.
* **Wem die Ausnahme gehört** (SPEC 7.6, DECISIONS.md 16.12.2026): `throwValueR` nimmt das geworfene Objekt aus seinem Besitzer (`excTravel`: der Scope der
  Wurfstelle, die catch-Variable eines Handlers, der es noch einmal wirft) - unterwegs gehört es niemandem, die Scopes, die das Abrollen verlässt, zerstören es
  nicht. Der Anfang der catch-Funktion (`init` der `case`-Zweige, cppgenerator3.c) verknüpft es mit der Liste des catch-Scopes (`excCatch(e, &O<n>)`; die Liste gibt es
  für jeden `try` mit `catch`, `xRegisterHandler` trägt sie in `needsList` ein). Der Scope wird wie bisher erst an der Landestelle verlassen, **nach** den Scopes
  der Wurfstelle (`deferCatchRelease`); dort stirbt die Ausnahme mit Destruktor, ObjExt und Trace. `return e` aus dem `catch` und `x = take e` / die Zuweisung an eine
  äußere Variable nehmen sie wie jedes Objekt aus der Liste. **`resume(wert)`** beendet den Handler sofort: `resumeThrowIn` nimmt den Wert (`transferTree`) aus den Listen
  der Scopes des `catch`-Blocks (oder der Funktion, die `resume` ruft), und an der Stelle, an der der Abbau den catch-Scope sonst aufschöbe, verlässt ihn
  `if (resumeHere()) { leave(..) }` gleich (`g_unwind` ist `UW_RESUME` mit dem Token dieses Wurfs); das `throw` übernimmt den Wert mit `adopt` in die Temporären der
  Anweisung. Eine Ausnahme, die niemand fängt, meldet das Hauptprogramm und baut danach ab (siehe unten); ein Callback, auf den niemand wartet, meldet sie (`fire_cbReport`) und zerstört sie
  (`excDiscard`); die eines Threads oder Jobs hängt `threadUnhandled`/`jobUnhandled` an den globalen Scope des Threads.
* **`finally`**: ein Block pro `try`, mit dem Abschluss (Nutzlast, Art) in zwei Operanden-Slots wie im Bytecode (`EnterFinallyNormal`, `PushJump`,
  `EndFinally`). `return` durch ein `finally` läuft statisch: der Generator kennt die offenen Handler an der Stelle (`Flow.Handlers`) und springt
  ins `finally`; `EndFinally` setzt die Rückkehr fort.
  **`finally` that is left by its own `throw` or `return` (Dec 2026).** The block is emitted as `<scope list>` plus, next to `EndFinally`, two calls: with the
  completion kind exception (1) or return (2) in the slot, `finallyHold(S(d-2), &<list of the block scope>, true)` at the start links an ownerless object payload
  to the list of the `finally` block (the list goes into `needsList`), and `finallyHold(..., false)` at the normal end unlinks it again. If the block is left by its
  own `throw`/`return`, the list is destroyed oldest first, so the displaced object dies before the objects the block declared; with a `throw` that is during the
  unwinding of the new exception (the new `catch` body has run on top before, `deferCatchRelease`), before the handler scope of the new exception.
* **Uncaught exception in the main program (Dec 2026).** `throwValueR` finds no handler: it reports and calls `fire_failEnd` (also at the end of the program with no earlier
  failure, `g_halting && !g_failExit`: a destructor that throws at the normal end no longer stops the program at once - since 17.12.2026 (3) it is **swallowed**: `reportDroppedAtEnd`
  (silent; a `-m debug` build writes `(dropped while the program ends: ...)`), `excDiscard` at once, the other destructors run, the exit code stays; the same for every exception after the first one: only
  the first sets `g_failExit` and asks the threads to leave, `first = !g_failExit && !g_halting`; the exit code of a program without threads is `g_failExit ? 1 : 0`, no longer `g_unwind.active ||`): `g_failExit = 1` (the exit code 1,
  `mainExitCode()`), the exception goes to the global scope (`takeGlobal`), with threads `terminateRequest(Int(1))`, then `unwindTo(UW_LEAVE, ...)` unwinds the
  frames up to `main` with their destructors and `finally` blocks, like `leave`. The end of `main` (`HaltCode`) sets `g_halting = 1`, with threads unwinds again
  when `g_failExit` is set, and destroys the global scope: an exception from a destructor there is reported (`g_halting && g_failExit` goes to `fire_failEnd` again: the new exception is
  taken by the global scope and the unwinding `UW_LEAVE` is set again, so the destruction continues) and dropped. The stack trace skips `<main>` while `g_halting` (the VM does not show it). This
  only exists when the program has `FIRE_EXCEPTIONS`: `RegisterTargets` calls `UseExceptions` for every class with a destructor, so an error without `try`/`throw`
  (a division by zero) runs the destructors natively as well. Crashes do not unwind.
* **`resume(value)` from a deeper function (Dec 2026).** `finishArgs(result, al)` of the calling function runs right after the call, before the `FIRE_UW` check. While
  a `UW_RESUME` unwinding is active and the argument list still holds something (a `take` argument of the call), `finishArgs` first passes the resume value on with
  `transferTree(g_unwind.value, &al, 1)`, so a value that `C` took is not destroyed at the end of `B`'s call of `C` before the throw site gets it. A call of a lambda
  takes `take` arguments like a method call (`takeArg`, `finishArgs` in `xCall`).

**Kopien von Values.** Ein Value hat 16 Byte; auf dem 8086 ist jede Kopie ein `rep movsw` mit rund 14 Byte Vorbereitung, auch ein Argument per Wert. Der Generator
vermeidet sie, wo es ohne Änderung der Aufrufkonvention geht (gemessen am Beispiel "Scene3D Physics" auf dos16: ~5300 Kopien im erzeugten Code vorher, ~3000 danach):
* **Alias-Slots** (`Flow.Alias`): `LoadLocal`/`LoadThis` eines Parameters, eines Block-Locals oder von `self` kopiert nicht, der Slot ist ein Alias der Variablen. Lesende
  Stellen (`SR`: Argumente, Empfänger, Feldzugriffe, Operanden, Besitzübergaben, Speichern in eine Variable) nehmen die Variable selbst; wer den Slot schreibt (`T`) oder als
  Value braucht (`S`), materialisiert ihn erst. Nur in geradem Code: jeder Sprung, jeder Fall in ein Sprungziel und jeder Befehl, der nicht `AliasAware` ist, materialisiert alle
  Aliase, ein Schreiben einer Variablen die Aliase von ihr. Nicht in Debug-Builds, nicht in Funktionen mit `try` (die Catch-Blöcke sehen die Slots) und nicht in solchen, die
  die Adresse eines Locals nehmen. Der Prolog `p = check(p)` (LoadLocal, CheckUnit, StoreLocal, Pop) prüft die Einheit am Parameter selbst (`adaptSlot(&P1, ...)`), und der
  Wert einer Zuweisung (`obj.f = v`), auf die ein `Pop` folgt, wird nicht mehr in den Slot kopiert.
* **Zeiger-Argumente**: Runtime-Funktionen, die einen Value nur lesen, gibt es auch mit Adresse (`leafAliveP`, `destroyedErrorP`, `retainP`, `releaseP`, `truthyP`, `objAtP`,
  `ctorEndP`, `adoptP`, `hoistFromP`, `transferTreeP`, `finishArgsP`, `claimToListP`); der erzeugte Code (`PointerArgs`) nimmt sie, wo das Argument eine Variable oder ein
  Slot ist. Wo der Compiler einbettet, ist der Code derselbe.
* **Zeigerkonvention** (`TargetProfile.Native.PointerCalls`: dos16, win16, dos32, bios16 - Open Watcom; `CppGenerator.PointerCalls.cs`): eine fire-Funktion nimmt ihre
  Values per Adresse, `static Value fN_p(const Value* self_p, const Value* P0_p, ...)`. Ein Value per Wert kostet dort an jeder Aufrufstelle eine Kopie von 16 Byte
  (`sub sp,16; mov di,sp; lea si; rep movsw`, rund 14 Byte Code je Argument), ein Zeiger `lea; push` (4-5 Byte). Im Rumpf ist ein Parameter, den die Funktion nur liest,
  `(*P0_p)` (`#define P0 (*P0_p)` um die Funktion); einen, den sie schreibt - eine Zuweisung, `++`, ein Feld, seine Adresse an etwas anderes als eine lesende
  `…P`-Funktion der Runtime (`guardSlot`, `adaptSlot`) -, kopiert sie beim Eintritt (`Value P0 = *P0_p;`). Beides geschieht auf dem C-Text: die Funktion, wenn sie
  fertig ist (`PointerFunction`), die Aufrufe im ganzen Programm am Ende (`PointerCallsPass`, ohne das C der Pakete): `fN(s0, s1)` wird `fN_p(&s0, &s1)`, wenn jedes
  Argument eine Variable des Aufrufers ist - ein Slot, ein Parameter, ein Block-Local, `self`, ein Element der Argumente eines Thunks; ein Ausdruck, eine globale
  Variable (`G…`) oder ein statisches Feld (`SF…`), das der Aufgerufene ändern könnte, während er seinen Parameter liest, gehen an eine Hülle `fN` mit Values, die es
  nur gibt, wenn sie gebraucht wird (auch für einen Funktionszeiger, etwa `ToString` in der Klassentabelle). Nicht dabei: Debug-Builds, Funktionen mit Frame (`try`),
  Exporte und Module (Linkage static/shared, Plugins). Ein C-Rumpf (Ebene 2) nimmt seine Values per Adresse und seine C-Zahlen per Wert
  (`fN_c_p(const Value* self_p, Real P0)`), seine Hülle mit Values alle per Adresse (`fN_p`). Physik-Beispiel auf dos16: geladen 565 588 → 564 692 Byte. Watcom gibt bei `s0 = fN_p(&s0, ...)` `&s0` auch als Rückgabepuffer; das ist richtig,
  weil die Rümpfe ihr Ergebnis in Slots bauen und erst beim `return` kopieren. Physik-Beispiel auf dos16: 650.288 → 644.512 Byte (−5,8 KB), geladen −5,9 KB.

Der Generator fügt die Prüfungen nur ein, wenn das Programm überhaupt `throw` oder `try` enthält (`FIRE_EXCEPTIONS`); sonst ändert sich der
erzeugte Code nicht. Wo nur der langsame Weg werfen kann, steht die Prüfung nur dort: ein Feldzugriff auf ein Objekt bekannter Klasse
(`if (!leafAlive(o)) { destroyedError(o); goto U..; }` - `destroyedError` wirft immer), die Prüfung eines deklarierten Typs (`GuardStmt`: der schnelle Weg - Art, keine Einheit,
kein Enum, die Breite - inline, sonst `v = guardSlotV(v, ...); FIRE_UW(U..)`: per Wert, nicht `guardSlot(&v, ...)`, damit die Adresse die Variable nicht in den Speicher zwingt, BENCHMARKS „Teil 5“) und die Prüfung einer Einheit (`adaptSlot(&v, ...)` an Ort und Stelle, ohne den
Value hin und zurück zu kopieren). Ein `==` (und die anderen Operatoren) geht nur über den Verteiler der Überladungen, wenn links ein Objekt einer Klasse mit Überladung stehen kann
(`LeftMayOverload`: eine Zahl, ein Bool, ein Array, `undefined`, ein Objekt einer Klasse ohne sie vergleicht direkt - `this.scene == undefined`). Typisiertes `catch` ordnet die Klasse über eine erzeugte Tabelle zu (`excMatches`: Klasse, Basisklassen, Interfaces).

Bekannte Abweichungen zur VM:

* `resume` geht nur an die Wurfstelle selbst. Läuft die Ausnahme an einem `try` ohne passenden `catch` vorbei (oder durch ein `finally`), ist die
  Wurfstelle schon abgerollt; `resume` meldet dann einen Fehler (die VM setzt dort an einer verschobenen Stelle fort).
* `resume` nach einer `UnitMismatchException` setzt hinter dem `CheckUnit` fort; die VM schiebt dort einen zusätzlichen Wert auf den Stack.
* Eine Ausnahme, die ein Destruktor wirft, wird beim Abrollen ignoriert.

### Der Stack-Wächter (`--stack-guard`)

Jede fire-Funktion außer der obersten Ebene prüft an ihrem Eintritt den Stapelzeiger (`if (FIRE_STACK_LOW()) { fire_guardTrip(); return ...; }`,
cppgenerator3.c) - daraus wird die `StackOverflowException` (STACKTRACE.md Abschnitt 14). Der Schalter: `--stack-guard on|off|auto`, im Projekt
`"stackGuard"`; `auto` (Vorgabe) ist aus in `performance` und an sonst - die Regel steht an einer Stelle (`fcStackGuardAuto`, linker.c). Aus erzeugt der
Generator die Zeile nicht (`FcLinked.noStackGuard`); ein Stack, der ausgeht, ist dann ein Absturz ("Fatal error: Stack overflow: the calls are nested too
deeply (SIGSEGV on the stack)", Exit-Code 70 - der Handler läuft auf seinem `sigaltstack`, unter Windows im VEH dank `SetThreadStackGuarantee`). Kosten
des Wächters: `fib(38)` 158 statt 141 ms (+12 %, gcc -O2).

### Der Absturzbericht eines Programms mit Fenster

Ein Programm mit `#noconsole` (`FcAsmInfo.gui`) bekommt in `fire_init` nach `fire_guardInit()` den Aufruf `fire_crashWindowed(<#name oder NULL>,
"native, target <Ziel>[, version a.b.c.d]")` (cppgenerator2.c); unter Windows erkennt die Runtime es auch am Subsystem der eigenen .exe. Endet es mit
einer unbehandelten Ausnahme, einem `fatal` oder einem Absturz, folgt dem Bericht auf stderr eine Meldung (Windows `MessageBoxW` über ein zur Laufzeit
geladenes user32, Linux `zenity`/`kdialog`, macOS `osascript`), die ihn als `crash-<Datum>_<Zeit>.txt` speichern lässt; `FIRE_CRASH_DIALOG=0` schaltet
sie ab, `save` speichert ohne Frage (`FIRE_CRASH_DIR`). Die Link-Zeile ändert sich nicht. Einzelheiten, und was im Signal-Handler und im VEH sicher ist:
STACKTRACE.md Abschnitt 15.

## Zeilen des Programms im C (`#line`)

Jede Instruktion steht im erzeugten C hinter einer `#line`-Direktive mit ihrer fire-Zeile (`#line 12 "/pfad/main.fire"`; eine Quelle ohne Datei heißt
`fire:source/N`, der Prelude und die Preludes der Imports `fire:prelude/N`). Die Instruktion als Kommentar dahinter (`#line 12 // 41: Add`) nur im
Debug-Build und mit `FIRE_C_COMMENTS=1`. Der Generator schreibt ein `#line` vor jede Zeile C einer Instruktion; der letzte Durchlauf jeder Datei
(`fgResolveLineResetsTo`, derselbe, der die Rücksprünge in die C-Datei schreibt) lässt ein `#line n` weg, das nur die Zeile wiederholt, auf der die Zeile C davor schon
steht, und hängt die nächste Zeile C an diese an (nach einem Leerzeichen) - der Code einer fire-Zeile steht so meist auf einer Zeile C, jede Anweisung
behält ihre fire-Zeile und die Zeilen danach ihre (geprüft mit `gcc -E`: jedes Token in derselben Datei und Zeile wie vorher). Nicht angehängt wird an
eine Direktive, eine Zeile mit oder in einem Kommentar, eine fortgesetzte Zeile und über 4 000 Zeichen; ein `#line` direkt vor einem anderen (eine
Instruktion ohne Code) fällt weg. spark: das C 75,5 → 56,3 MB, 2,20 → 0,87 Mio. Zeilen. Nach jeder Funktion nennt sich die C-Datei wieder selbst (`#line <eigene Zeile>
"fire_program.c"`), damit die Hilfsfunktionen, Tabellen und Wrapper ihre echten Zeilen behalten. So zeigen gdb/lldb, die Meldungen des C-Compilers und
Absturzberichte fire-Zeilen: `gdb -ex "break main.fire:7"` hält an der Zeile, `bt` zeigt die Aufrufer mit ihren fire-Zeilen. Das gilt in jedem Modus;
`"lineDirectives": false` im Ziel von `fire.native.json` schaltet es ab (das C liest sich dann als C).

## Teilfunktionen großer Funktionen

Ein C-Compiler optimiert viele kleine Funktionen viel schneller als eine riesige: der aus `MainWindow.fxml` erzeugte Konstruktor von spark (316 KB C, ohne
Schleife) brauchte mit gcc `-O2` allein 56 s, die übrigen 1,7 MB seiner Einheit 24 s; MSVC `/O2` ist bei riesigen Funktionen noch empfindlicher. Eine
Funktion, deren Rumpf mindestens 32 KB C hat (ohne die `#line`-Zeilen; `FIRE_PART_KB`, zum Testen `0`: jede Funktion, Stücke ab 16 Bytes) und **keinen Sprung zurück** (keine Schleife), bekommt ihren Rumpf in
**Teilfunktionen** zerlegt (`SplitParts`, cppgenerator3.c; nicht im Debug-Build, nicht `<main>`, nicht mit `try` oder C-ABI):

* Die Variablen liegen im Frame (`FR_fN`, wie bei einer Funktion mit `catch`-Blöcken: `#define s0 (FR->s0)`); jede Teilfunktion
  (`static FIRE_NOINLINE int fN_part3(FR_fN* FR)`) ist ein Stück des Rumpfs, wörtlich, und gibt 0 zurück oder `k + 1` für das Abwickeln nach `Uk` (ihre
  eigenen Marken `Uk:; return k + 1;`); an ihrer Stelle steht im Rumpf der Aufruf (`if (fN_part3(FR)) goto U1;`, mehrere Ziele: ein `switch`) hinter dem
  `#line` ihrer ersten Zeile.
* Geschnitten wird nur auf der äußersten Ebene des Rumpfs (keine offene Klammer), vor einem `#line`, an keiner Stelle zwischen einer Marke `L..` und
  einem Sprung dorthin (ein Sprung bleibt in seinem Stück); eine Anweisung mit `return` bleibt in der Funktion; eine Deklaration auf der äußersten
  Ebene (`TArgs ctargs = ...`) lässt die Funktion ganz. Ein Stück hat etwa 12 KB Code.
* `FIRE_NOINLINE` (fire_cc_*.h: gcc/clang `noinline`, MSVC `__declspec(noinline)`), sonst setzte gcc die einmal aufgerufenen Stücke wieder ein.

Das Verhalten ist dasselbe (derselbe Code in derselben Reihenfolge, Stack-Traces über `TF` im Frame, Zeilen über `#line`); nur die Variablen des Rumpfs
stehen im Speicher statt in Registern - deshalb nur ohne Schleifen. In spark trifft es den fxml-Konstruktor (28 Teile), `SparkCircuit.CircuitEditor.construct` und `Circuits.Models.Fill`.

## Debug-Builds

Im Modus `debug` (`#debug`, `-m DEBUG`) wird das Programm für den Debugger von spark gebaut (ROADMAP §8, Protokoll: [NATIVE_DEBUG_PROTOCOL.md](NATIVE_DEBUG_PROTOCOL.md)):

* **Übersetzt** mit `-O0 -g` (msvc `/Od /Zi`) und nicht gestrippt (die Symbole); der Generator lässt aber weg, was das Programm nie erreicht, wie im
  Release-Build (Stufe 3, "Größe des Programms"; `--keep-all` behält alles). Release und Performance sind nicht über spark debugbar. `NativeBuilder` erkennt den Debug-Build an
  `#define FIRE_DEBUG 1` am Anfang des Programms.
* **Schatten-Stack**: jede fire-Funktion hat einen Wrapper (`fN` ruft `fN_b`), der einen Frame (`DbgFrame`, `fire_debug.h`) auf den Stack des Threads legt und
  beim Verlassen wieder abnimmt. Der Frame kennt die Funktion, die Adressen ihrer Variablen (`dv_[]`, auch die der Catch-Blöcke: eine Funktion mit `try`
  hält im Debug-Build alle Variablen im Frame-Struct), ihr `this` und die Stelle (Quelle, Zeile, Scope-Zustand).
* **Haken** an denselben Stellen, an denen die Einzelschritt-Schleifen der VM eine neue Position sehen - am Anfang jedes Bereichs der Zeilentabelle und an jedem
  Sprungziel: `FIRE_DBG_L(quelle, zeile, zustand)` schreibt die Stelle in den Frame und ruft, nur wenn ein Debugger verbunden ist (`g_dbgArmed`), `fire_dbgLine`.
  Ein Wrapper prüft beim Zurückkehren die Stelle des Aufrufers noch einmal (die VM sieht nach `Return` eine neue Position: ein Haltepunkt auf der Zeile des
  Aufrufs trifft wieder), ebenso das Weitermachen an der Wurfstelle nach `resume`. Ohne Debugger kostet ein Haken einen nicht genommenen Sprung. Gemessen
  (`Fib(30)` und eine Schleife über 3 Mio.): Release `-O2` 0,035 s, Release mit `-O0` 0,33 s, der Debug-Build ohne Debugger 0,38 s, mit verbundenem
  Debugger und einem Haltepunkt 0,6 s.
* **Was die VM verschachtelt ausführt**, ist für Haltepunkte und Schritte unsichtbar (wie in der VM, die es innerhalb einer Instruktion laufen lässt):
  Getter und Setter von Properties, Destruktoren, Operatoren, `GetIndex`/`SetIndex`, Standardwerte von Parametern, Umrechnungen von Einheiten (diese
  Funktionen sind "hidden"), `ToString()` bei der Umwandlung in Text, die Ausnahmen der Runtime, der Enumerator eines Arrays und Lambdas, die die Runtime
  oder ein Native aufruft (`g_dbgNest`).
* **Catch-Blöcke** laufen auf dem Stack der Wurfstelle; solange sie laufen, ist der Frame ihrer Funktion oben (die VM hat die Frames der Wurfstelle
  verlassen), danach wieder die Wurfstelle (für `resume`).
* **Statische Tabellen** je Funktion: die Ebenen ihrer Scope-Zustände mit den Namen der Variablen (wie `VM.DebugScopeChain`: der Name aus dem `DeclareLocal`,
  Parameter aus `DebugLocalNames`, sonst `(local N)`), dazu die Globals (`g_dbgGlobalCount` zählt die bisher angelegten), die Felder jeder Klasse, die
  Quellen mit Datei und SHA-256 (`LinkedProgram.SourceHashes`) und ein Setter je Feld für `set` (`fire_dbgSetField`).
* Ein Debug-Build hat immer Ausnahmen (`FIRE_EXCEPTIONS`): jeder Laufzeitfehler ist eine Ausnahme, an der der Debugger anhalten kann. Eine Ausnahme, die kein
  `catch` des Threads nehmen würde (`wouldBeCaught`), hält vor dem Abrollen an; `resume` lässt den `throw` `undefined` ergeben.
* **Der Agent** (`fire_debug.h`, `FIRE_DEBUG_AGENT`: posix, windows, freertos, esp32, esp8266) ist ein eigener Thread (auf FreeRTOS eine Task mit
  `FIRE_DEBUG_STACK_BYTES`, Standard 8192, Priorität `FIRE_DEBUG_PRIORITY`). Mit `FIRE_DEBUG=tcp:127.0.0.1:PORT;token=T` verbindet sich das Programm beim Start
  mit spark und wartet vor der ersten Instruktion; ohne die Variable läuft es ohne Debugger. Weitere Transporte (Protokoll, "Transport"): `FIRE_DEBUG=stdio`
  (gerahmt über stdout/stdin), auf dem ESP32 fest die Konsolen-UART (`FIRE_DEBUG_TRANSPORT_UART`), auf FreeRTOS fest stdio (`FIRE_DEBUG_TRANSPORT_STDIO`) -
  gerahmt wartet das Programm höchstens 3 s auf den Debugger. Er liest Werte nur, solange ihr
  Thread steht, ruft nie fire-Code zum Anzeigen auf und fasst keinen Zähler an; `set` führt der angehaltene Thread selbst aus.
  Ein angehaltener Thread wartet und gibt seine Sperren ab, die anderen laufen weiter; neue fire-Threads melden sich und laufen mit den Haltepunkten los.
  **Ohne die GIL** (seit 22.11.2026 auch der Debug-Build, mit Tasks wie Release): die Befehle, die Werte lesen (`scopes`, `this`, `globals`, `expand`),
  beantwortet nicht der Agent, sondern ein angehaltener Thread selbst (eine `DbgTask` wie `set`): er nimmt seine Sperren wieder (das Hauptprogramm seinen
  Bereich, ein fire-Thread die Leseseite des geteilten Bereichs - `strandAcquire`), schreibt die Antwort und gibt sie ab. Was er zeigt, sind seine eigenen
  Werte (kein anderer Strang erreicht sie: Besitz) und die Globals des Hauptprogramms unter der Sperre der Globals - die anderen laufen derweil weiter, und
  nichts wird gelesen, während ein anderer Strang es schreibt. `globals` und `expand` eines Globals beantwortet das Hauptprogramm, wenn es steht, sonst ein
  anderer angehaltener Thread; laufen alle, ist die Antwort `the program is running` (mit der GIL las der Agent sie zwischen zwei Zeilen der anderen). Die
  Tabelle des Profilers hat dann eine Sperre für sich. Ein Thread muss dafür nicht an einem "sicheren Punkt" stehen: gelesen wird nur von einem Strang,
  der an seiner Zeile steht (`dbgPark`), und dort hält er keine Sperre, die ein anderer bräuchte.
* Getestet in `fire.Testing` (`NativeDebugTests.cs`, Fälle "Native-Debugger"): 22 Skripte (Schleifen, Rekursion, Objekte, Properties, Destruktoren, Lambdas,
  try/catch/finally/resume, Strings, Einheiten, Arrays, statische Felder, Vererbung, Operatoren/ToString, Standardwerte, break/continue, Listen,
  unbehandelte Ausnahmen), je Haltepunkte/Schritte mit Aufrufstapel, Scopes, `this` und Globals sowie jeder Step Into und Step Over vom Start bis zum
  Ende gegen die VM; dazu `#line`, gcc/clang/tcc ohne Warnung, gdb, `expand`/`set`, `pause`, `detach`, Threads, unter AddressSanitizer/UBSan; der Agent für Windows mit MinGW unter Wine.
  Gerahmt: drei Fälle über `FIRE_DEBUG=stdio` und zwei auf dem FreeRTOS-Simulator (`native/sim`, Ziel `freertos`) mit denselben Plänen gegen die VM, die Eingabe
  des Programms durch den Agenten, Text, der wie ein Rahmen aussieht, ein verfälschter Rahmen, die Wartezeit ohne Debugger; ein ESP32 unter QEMU (siehe "ESP32").

## Stack-Traces

Eine Ausnahme bekommt bei ihrem ersten Wurf den Trace des Stacks ([STACKTRACE.md](STACKTRACE.md), Stand in Abschnitt 13), in Release standardmäßig mit
Zeilen, in Performance nur auf Wunsch (`#stacktrace lines|calls|off`, `"stackTrace"` im Projekt oder im Ziel von `fire.native.json`, `--stacktrace`):

* **Schatten-Frames**: jede fire-Funktion, die werfen kann, hat einen Frame auf dem C-Stack (`FireTFrame TF`: der Frame des Aufrufers, ihr Deskriptor, ihre
  Zeile), den sie am Anfang auflegt (`FIRE_TF_ENTER`) und vor jedem `return` abnimmt (`{ FIRE_TF_LEAVE(TF); return x; }` - ein Ausdruck, der kein Name oder
  keine Konstante ist, wird vorher berechnet). Der oberste Frame ist ein Wert des Strangs (`g_traceTop`: ohne Threads eine globale Variable, mit Tasks im
  Zustand des Tasks). Die Zeile steht dort, wo eine Zeile der Zeilentabelle beginnt und an jedem Sprungziel (die Stellen von `FIRE_DBG_L` im Debug-Build):
  `TF.line = 12;` - nicht in Funktionen des Preludes (ihr Frame zeigt keine Zeile) und nicht bei `calls`. Eine Funktion mit Code in mehreren Dateien (die
  oberste Ebene eines Programms aus mehreren Quellen) wechselt dort auch den Deskriptor (`TF.fn = &kFI_fN[1];`).
* **Deskriptoren**: `static const FireFnInfo kFI_fN[] = {{"Store.Find", "main.fire"}}` - der Name nach `TraceNames`, die Datei nach
  `LinkedProgram.TraceFiles`; statische Daten des Moduls, das die Funktion hat (eine Bibliothek trägt ihre eigenen).
* **Catch-Blöcke** machen den Frame ihrer Funktion zum obersten, solange sie laufen (`FIRE_TF_CATCH(TF)` ... `FIRE_TF_CATCH_END(TF)` vor jedem `return`):
  ein Wurf im Catch-Block zeigt nicht die Frames der ersten Wurfstelle, `resume` findet die Zeile der Funktion unverändert.
* **Kein Frame**, wenn die Funktion nicht werfen kann: ihr Code ruft nur `Int`/`Float`/`Bool`/`Undef`, sich selbst und Funktionen ohne Frame (ein Fixpunkt über
  die Runden des Generators; `M.Fib`, Getter einer Konstante). Ihre Zeilen fallen weg.
* **Aufnehmen**: `throwValueR` (`fire_traceThrowHere`) läuft über die Frames, wenn das Objekt noch keinen Trace hat; ein Programm ohne Ausnahmen druckt die
  Frames in `fatalException`. Threads: der Generator setzt vor `fireThread` `g_traceStartAt = "main.fire:40"`, der Start macht daraus die Zeile `in thread
  'Fire #1', started at ...` (`fire_traceThreadLine`, `ThreadStart.trailer`); das Warten (`Completion.Wait`, die Antwort eines Aktors) hängt den Abschnitt
  `--- awaited at ---` an (`fire_traceAwaitedHere`, dieselben Stellen wie die C-VM).
* **`off`** erzeugt nichts davon (das C ist das von vorher; mit Modulen setzt `fire_main` `g_stackTrace = FIRE_TRACE_OFF`, damit die Frames einer
  Bibliothek, die mit Frames gebaut ist, nicht erscheinen), **`calls`** keine Zeilen (`g_stackTrace = FIRE_TRACE_CALLS`). Die Einstellung gehört zum
  Schlüssel des Caches der statischen Bibliotheken (`stacktrace <mode>`).
* **Debug-Build**: derselbe Frame neben dem `DbgFrame` (einfacher als den `DbgFrame` zu lesen, dessen Namen die des Debuggers sind; ein Debug-Build ist ohnehin
  langsam).
* Ausnahmeklassen haben im Deskriptor das Bit 2 (`FireClassDesc.flags`): `print(e)` gibt `Klasse: message` wie die VMs.

## Messwerte

**C gegen C++** (während des Ports, gcc 13 `-O2`, beste von 25 Läufen, mit Prozessstart): die neun Benchmarks von `fire.Benchmarks` waren als C 4-16 % schneller
als der C++-Code davor. 2 Millionen Aufrufe einer Funktion mit `try`/`catch`: 12,9 ms (C++: 15,2 ms) - mit allen Variablen im Frame waren es 34,7 ms, daher hält
der Frame nur, was die Catch-Blöcke benutzen.

### Benchmarks vor und nach dem C-Port

Verglichen: der Generator vor dem Port (Commit `9de4c77`, der Vorgänger von `b0c73d9` "native-c: C runtime fire_rt.h"; erzeugt C++ gegen `fire_rt.hpp`) und der
heutige (C11 gegen `fire_rt.h`), dieselben neun Programme aus `src/fire.Benchmarks/BenchmarkScripts.cs` (heute `tests/bench`), jeweils mit `forge build --engine native` gebaut - also
`g++ -std=c++17 -O2` gegen `gcc -std=c11 -O2` (sonst dieselben Schalter: `-Wall -Wextra -pthread -s`). Rechner: Intel Xeon @ 2,10 GHz (4 vCPUs, VM), Linux 6.18,
gcc/g++ 13.3.0. Gemessen wird die Wandzeit eines Programmlaufs mit Prozessstart; alt und neu laufen abwechselnd, die Tabelle zeigt das Minimum (60 Läufe je
Programm, bei den 20-fachen 20 Läufe). Auf dem Rechner liefen gleichzeitig andere Prozesse (Last ~4); die Mediane geben dasselbe Bild. Die Ausgaben sind in
allen Fällen gleich. Weil die Programme nur wenige Millisekunden laufen, gibt es jedes zusätzlich mit etwa 20-facher Arbeit (größere Schleifenzahlen, `Fib(29)`
statt `Fib(23)`) - dort zählt der Programmstart kaum noch.

| Benchmark | C++ vorher | C jetzt | Verhältnis | 20-fach: C++ vorher | C jetzt | Verhältnis |
|---|---:|---:|---:|---:|---:|---:|
| leeres Programm (`print(0)`) | 1,73 ms | 1,20 ms | 0,69 | - | - | - |
| `loop` | 2,74 ms | 2,15 ms | 0,79 | 27,7 ms | 26,4 ms | 0,95 |
| `float` | 5,48 ms | 5,05 ms | 0,92 | 81,8 ms | 81,2 ms | 0,99 |
| `fib` | 1,95 ms | 1,39 ms | 0,71 | 8,7 ms | 7,5 ms | 0,85 |
| `method` | 1,84 ms | 2,66 ms | 1,44 | 8,8 ms | 34,3 ms (jetzt ~10 ms) | 3,88 (jetzt ~1,1) |
| `array` | 6,63 ms | 5,84 ms | 0,88 | 84,6 ms | 73,6 ms | 0,87 |
| `string` | 2,61 ms | 2,13 ms | 0,81 | 18,7 ms | 20,2 ms | 1,08 |
| `alloc` | 3,16 ms | 2,58 ms | 0,82 | 34,5 ms | 27,4 ms | 0,79 |
| `lambda` | 3,63 ms | 3,18 ms | 0,88 | 41,4 ms | 42,5 ms | 1,03 |
| `list` | 4,41 ms | 3,87 ms | 0,88 | 44,9 ms | 47,6 ms | 1,06 |

Alle neun ließen sich mit dem alten Generator bauen. Was man sieht:

* Der **Programmstart** ist als C gut 0,5 ms kürzer (keine libstdc++, keine statischen Initialisierer); bei den Programmen, wie sie in `fire.Benchmarks` stehen,
  macht das den größten Teil des Unterschieds aus.
* Die **reine Rechenzeit** (20-fach) ist meist gleich oder etwas besser: `fib` (Aufrufe) und `alloc` (Objekte anlegen und freigeben) 15-20 % schneller, `array`
  13 %; `string`, `lambda` und `list` liegen innerhalb von ±8 % (die Mediane: 0,97/1,02/1,04 - Rauschen).
* **`method` ist langsamer - nicht wegen C**, sondern wegen einer späteren Änderung des Generators (Zugriffsschutz): weil `List` (und die Hashtabelle hinter `Dictionary`) im Prelude ein
  privates Feld `count` haben, gehen `this.count` lesen und schreiben im Benchmark über die allgemeinen Zugriffsfunktionen `gf_count`/`sf_count` (mit
  Klassen-Switch und Prüfung des Aufrufers) statt direkt auf das Feld. Mit dem Feld umbenannt (`tally`) braucht die C-Fassung 8,3 ms - so viel wie der C++-Code.
  **Behoben:** Ein Feld, dessen Name irgendwo privat oder geschützt ist, liest und schreibt der Generator jetzt direkt über den Index, wenn der Typ des Objekts
  bekannt ist und der Code der Funktion das Feld auf jeder möglichen Klasse benutzen darf (die Prüfung steht dann schon beim Übersetzen fest, z. B. `this.count` in
  einer Methode von `List`); `method` braucht damit wieder ~10 ms. Dasselbe gilt jetzt für Methoden und Properties: ein Programm, das in einer Schleife eine
  private Methode, eine private Property und eine geschützte Methode über `this` benutzt, braucht 36 statt 50 ms.

Rechner dieser Sitzung, g++ 13 `-O2`, VM im Modus *Performance*, Zeiten ohne Prozessstart (1,3 ms):

| Benchmark | VM | erzeugt (g++ -O2) | Faktor |
|---|---:|---:|---:|
| `loop` (1,5 Mio. Iterationen, Int) | 158 ms | 2,3 ms | ~68x |
| `float` (600 000 Iterationen) | 99 ms | 5,3 ms | ~19x |
| `fib` (rekursiv, `Fib(23)`) | 29 ms | 1,3 ms | ~21x |
| `method` (250 000 Methodenaufrufe, Felder) | 59 ms | 2,6 ms | ~23x |
| `array` (Array füllen und summieren) | 126 ms | 4,6 ms | ~28x |
| `string` (Verkettung, Zeichenkettenmethoden) | 39 ms | 1,9 ms | ~21x |
| `alloc` (60 000 Objekte erzeugen und freigeben) | 38 ms | 1,9 ms | ~20x |
| `list` (`List` aus dem Prelude, `foreach`) | 44 ms | 3,4 ms | ~13x |

Damit laufen alle neun Benchmarks nativ (`lambda` siehe unten). Mit clang++ sind die Werte ähnlich.

*Handgeschrieben generisch* heißt: alles bleibt ein getaggter `Value`, so wie es der Generator erzeugt; mit nackten `int64`/`double`
(Typinferenz) wird `fib` weitere ~4x schneller (`native/spike/spike.cpp`). Die Zahlen sind Momentaufnahmen von einer
einzigen Maschine, keine Garantie.

### Generische Werte ohne Aufruf für Zahlen (13.12.2026)

Profil (callgrind, `-O2`) des erzeugten C für `array` (`var a = new int[n]` auf oberster Ebene, `total = total + a[i]`): der Zugriff auf Arrays und Variablen, deren Typ der Generator nicht kennt
(offene Arrays, `any`, untypisierte Globale), ruft je Element `arrayGet`/`arraySet`, `retain`/`release`, `claimToList`, `hoistFrom` und `adopt` - jede Funktion prüft zuerst, ob der Wert überhaupt etwas
zu besitzen oder zu zählen hat (eine Zahl hat nichts), und der Aufruf kostet mehr als diese Prüfung. Jetzt steht die Prüfung am Aufrufer (Laufzeit, `fire_rt.h`; Verhalten, Fehler und Fehlertexte gleich,
die alten Funktionen sind der Rückfall):

* `aget_g`/`aset_g` (die erzeugten Helfer für `a[i]`, `a[i] = v`) rufen `arrayGetQ`/`arraySetQ`: ein lebendes Array, ein `int`-Index im Bereich - ungetypt (Zuweisung mit `retainQ`/`releaseQ` des alten und
  neuen Werts), oder gepackt `int`/`float` mit einer einfachen Zahl - erledigen sie an Ort und Stelle, alles andere (Puffer, String, Klasse mit `GetIndex`, ein Fehler, gewandelte Elemente) `arrayGet`/`arraySet`.
* `retainP`/`releaseP`: "String oder Lambda?" am Aufrufer (`isRef`), das Zählen in `retainCounted`/`releaseCounted` (nicht inline).
* `claimToListP`, `hoistFromP`, `adoptP`: nur ein Wert mit Kopf (`FIRE_OWNKIND`: Objekt, Lambda, Array, Puffer) bzw. gezählter (`adopt`) ruft die Funktion.

Messwerte (gleiche Sitzung, unter Last, CPU, Minimum von 5 Läufen): `array` 4,21 s -> 1,83 s (297 -> 157 Instruktionen je Element), `list` 9,10 -> 7,91 s, `lambda` 2,46 -> 2,02 s, `fib`
unverändert, `alloc` +3 % (Rauschen), Debug-Build von `array` nicht langsamer; ausführlich in [BENCHMARKS.md](../BENCHMARKS.md). Versucht und verworfen: der Operator-Wrapper `ov_<op>` mit dem Test
`a.kind == K_Class` inline und der Klassen-`switch` in einer eigenen Funktion (weniger Instruktionen, aber `array` 1,8 -> 2,2 s: der inline `addR` macht `main` größer und die Register knapp).

Bewusst nicht geändert (Semantik oder Größe, Vorschläge in BENCHMARKS.md): die Typen untypisierter Globaler aus ihrem Initialisierer (offene Arrays nehmen jeden Wert), das Enumerator-Protokoll von
`foreach` über `List`, `holdTemp` des Aufgerufenen und der `FIRE_UW`-Test nach Aufrufen von Funktionen ohne Frame.

### Klassen-Deskriptoren statt `switch` in den Hooks der Runtime (ROADMAP 9, A0)

Was die Runtime über eine Klasse wissen muss - ihr Name (`className`), die Destruktoren ihrer Kette (`runDestructors`), `ToString()` (`userToString`), das Feld
der Nachricht einer Ausnahme, die nichts fängt (`excMessageIndex`: das geschützte (protected) Feld `message` hinter der Property `Message` von Exception; eine eigene Klasse
Exception des Programms darf sie auch in einer Auto-Property oder einem Feld `Message` halten), das ganzzahlige Feld `Ticks` eines TimeSpan (`timeObjTicks`) und welche `catch`-Typen ein Objekt ist
(`excMatches`) -, steht in einer Tabelle `FireClassDesc kClassDescs[]` (eine Zeile je Klassen-Id, `fire_init` setzt `g_classDescs`), nicht mehr in je einer generierten
Funktion mit einem `switch` über die Klassen-Ids. Die Funktionen sind jetzt Teil der Runtime (`fire_rt.h`, am Ende). Der `catch`-Typ `Exception` hat immer die Id 0
(`FIRE_EXC_ANY`), jede Klasse listet die Ids der übrigen `catch`-Typen, die sie ist. Das ist die Voraussetzung dafür, dass Module ihre Klassen selbst beschreiben
(Abschnitt "Getrennte Übersetzung: `linkage`").

Gemessen (gcc 13 `-O2`, eigene Programme: die Benchmarks von `fire.Benchmarks` mit etwa 20-facher Arbeit plus `exceptions` - 300 000 geworfene Ausnahmen
zweier Klassen einer Hierarchie, zwei `catch` - und `virtual` - Aufrufe über die Basisklasse, `ToString`, ein Destruktor), alt und neu abwechselnd, 30 Läufe, mit
Prozessstart; gleiche Ausgaben:

| Benchmark | vorher min | nachher min | Verhältnis | Median-Verhältnis |
|---|---:|---:|---:|---:|
| `alloc` | 43,8 ms | 45,1 ms | 1,03 | 0,98 |
| `exceptions` | 44,5 ms | 44,5 ms | 1,00 | 1,03 |
| `fib` | 12,5 ms | 13,0 ms | 1,04 | 1,01 |
| `list` | 88,3 ms | 89,2 ms | 1,01 | 1,03 |
| `method` | 15,8 ms | 14,4 ms | 0,91 | 0,89 |
| `string` | 31,2 ms | 30,0 ms | 0,96 | 0,96 |
| `virtual` | 58,0 ms | 58,4 ms | 1,01 | 0,96 |

Alles innerhalb des Rauschens (±4 %, Last auf dem Rechner ~1). Die gestrippten Programme sind 0-8 KB größer (Seitengrenzen; die Tabelle ersetzt die Switches).
Nach Phase A (Module; mit `linkage` `"source"` ändert sich am erzeugten C nur ein Feld der Tabellen von `try`) noch einmal gegen den Stand vor A0, dieselbe Messung:
min-Verhältnis `alloc` 1,00, `exceptions` 1,03, `fib` 1,03, `list` 1,01, `method` 0,92, `string` 0,99, `virtual` 1,02 (Mediane 0,94-1,05) - Rauschen.

### Speicher von forge-c beim Übersetzen (30.11.2026)

Gemessen mit `FORGE_MEMSTAT` (eine zeitweilige Instrumentierung: Arena und VmHWM nach jeder Phase und jeder Runde des Fixpunkts, nicht im Repository) und
einem Stichproben-Profiler der Arena (Aufrufstapel bei jedem neuen Block von 64 KB), am Beispiel spark (`tools/spark/app`, nativ):

| Größe | spark |
|---|---:|
| Quellen (mit Prelude und Packages) | 50 Dateien, 2,19 Mio. UTF-16-Einheiten (4,4 MB) |
| Tokens | 390 480 (je 88 Bytes) |
| Klassen des Programms / erreicht | 471 / 309, 4 313 Methoden |
| erzeugte Funktionen | 4 340 (Bytecode zusammen 637 KB) |
| C der Funktionen / ganzes C | 36,8 MB / 49,3 MB (davon 21,7 MB `#line`-Zeilen: 387 882, eine je Instruktion, mit dem vollen Pfad) |
| größte Funktion | 1,9 MB C (die aus `MainWindow.fxml` erzeugte) |
| Runden des Fixpunkts | 16 |

**Wohin der Speicher ging** (vorher, Stand clippy c66ba755): alles liegt in der einen Arena des Kontexts, nichts wird vor dem Ende frei. Der Fixpunkt (`Run`)
erzeugt in jeder Runde *jede* Funktion neu; was eine Runde dabei anlegte (Texte, Schlüssel, Listen), blieb liegen - rund 1 GB je Runde bei 4 300 Funktionen,
"out of memory" nach 10 Runden (über 10 GB ohne Grenze). Die größten Posten: der Schlüssel jeder Methodensuche (`fgCandidates`, 2,4 GB über alle Runden),
`MethodsFor` (eine neue Liste je Aufruf, 1,2 GB), die sortierten Locals, Variablenschlüssel und Listen jeder Ausgangsmarke (`ExitLabel`/`ReleaseScopes`), der Text
jeder Funktion in jeder Runde (zweimal: `fcBufDone` und `PointerArgs`), die dekodierten Instruktionen, die Tabelle der Aufgerufenen der Stack-Traces (bei jeder neuen
Funktion neu gebaut), die Kopie der Klassenliste je Feld und Dispatcher (`RegisterTargets`), die Feldhelfer, die der Fixpunkt nur ihrer Registrierungen wegen
erzeugt. Vor dem Generator: die Tokens (die Verdopplung ließ jede alte Liste in der Arena: doppelte Größe) und TC036 (`CheckStoredLocal` sammelte für jedes
Local die Knoten des ganzen Blocks neu - quadratisch in der Blockgröße).

**Was geändert ist** (das erzeugte C ist Byte für Byte gleich: 62 Fälle der Konformanz, Debug, `--split`, Docking, UI, ember): eine Scratch-Arena je Chunk
(`FG_TMP`, freigegeben mit den Flusszuständen am Ende von `GenerateChunkCore`) für alles, was nur während des Chunks lebt (Suchschlüssel, sortierte Listen,
die Zeilen von `E`/`EMIT`, Kommentare, `#line`, Ausgangsblöcke, Kopien zum Durchlaufen); Schlüssel auf dem Stack und nur beim Einfügen kopiert; `MethodsFor`
einmal je Klasse/Name/Argumentzahl; eine leere Kandidatenmenge für alle Klassen ohne die Methode; jede Chunk-Dekodierung einmal; der Text einer Funktion bleibt,
wenn eine Runde denselben macht; die Feldhelfer des Fixpunkts schreiben ihren Text in die Scratch-Arena; die Tokens in eigenem Speicher, einmal in passender
Größe in die Arena; TC036 geht den Rest des Blocks direkt durch, die Namen eines Blocks einmal.

| Programm | forge-c Spitze vorher | nachher | Zeit forge-c (bis C fertig) vorher | nachher |
|---|---:|---:|---:|---:|
| spark (`--quick` und ohne) | > 10 GB (OOM) | 1,63 GB | - | 47 s |
| Docking (Sample) | 1 417 MB | 467 MB | 8,3 s | 5,0 s |
| UI (Sample) | 863 MB | 325 MB | 4,3 s | 3,0 s |
| ember | 1 148 MB | 338 MB | 6,2 s | 4,6 s |
| Http (Sample) | 186 MB | 104 MB | 0,8 s | 0,9 s |
| Scene3D (Sample) | 113 MB | 94 MB | 0,4 s | 0,4 s |

spark nativ: `--quick` 135 s gesamt (40 Einheiten mit `-O0`), ohne `--quick` 458 s (`-O2`); cc1 braucht für die größte Einheit (4,1 MB C) 676 MB mit `-O2`,
225 MB mit `-O0` - die Größe der Einheiten muss nicht angepasst werden. Das Programm läuft (`--picture`, `--play` von `tests/spark/solution`), `forge test
tools/spark/app/spark.fireproj --engine native`: 19 von 19 (500 s, Spitze 2,0 GB).

**Was noch fehlt bis unter 100 MB** (spark, nachher): Frontend 268 MB (Tokens 34, Parser 32, Resolver 45, Typprüfer 110, Compiler 46), Fixpunkt +1,17 GB
(je Runde ~65 MB, 10 Mio. Allokationen, die keine Runde überleben, aber in der Arena des Kontexts liegen), Zusammenbau +160 MB (der Text 49 MB als Puffer und
als Kopie, die Funktionen 37 MB). Die theoretische Untergrenze liegt bei einigen 10 MB: der Quelltext 4,4 MB, ein AST von etwa 0,65 Mio. Knoten (~20-30 MB),
das übersetzte Programm < 10 MB (637 KB Bytecode plus Konstanten und Klassen), die Tabellen des Generators (4 340 Funktionen, 1 916 Dispatcher, 1 823 Feldnamen,
1 624 Strings, Typen der Variablen) ~10-30 MB, das C muss nicht im Speicher stehen. Dafür braucht es Umbauten:

1. **Fixpunkt in einer Arena je Chunk** (−1,1 GB): `GenerateChunkCore` arbeitet ganz auf einem Scratch-Kontext (`g->c` zeigt dorthin), nur die Registrierungen
   (GetFunc/fgFuncNew, RegisterClass, Dispatcher, CString/Constant, UnitId, CAbi, Typ-Argumente, die Felder der Funktion, die andere Funktionen lesen) schreiben
   mit dem dauerhaften Kontext. Absichern: ein Modus, der die freigegebenen Blöcke mit `mprotect(PROT_NONE)` sperrt statt sie freizugeben, und die Konformanz
   `native` darin - jeder Zugriff auf Scratch-Speicher nach dem Chunk stürzt mit dem Ort ab.
2. **Das C nicht im Speicher halten** (−~130 MB): der Text einer Funktion zählt nur in der letzten Runde - nach dem Fixpunkt eine Runde, die direkt in die Dateien
   (die Einheiten von `--split`) schreibt; die Teile des Kopfs und der Tabellen ebenso.
3. **Frontend in einem eigenen Kontext** (−~250 MB): Lexer, Parser, Resolver und Typprüfer arbeiten auf einem Kontext, der nach dem Bytecode-Compiler frei wird;
   der Compiler legt das Programm (Chunks, Konstanten, `FcRtClass`, die Feldinformationen, die der Generator liest) im Kontext des Generators an.
4. **Tokens je Datei** (−34 MB): der Parser hält nur die Tokens der Datei, die er gerade liest.
5. **`#line` ohne Dateinamen**, wenn sich die Datei nicht ändert (C: `#line n` behält die Datei; in einem letzten linearen Durchlauf wie `ResolveLineResets`,
   je Einheit): das C 49 → ~30 MB, der Übersetzungslauf von gcc kürzer.

**Zweite Runde (01.12.2026)** - die Schritte 1, 2, 4 und 5 sind gemacht, 3 nicht:

* **Scratch-Arena** (`FcCtx.scratch`, util.c): Blöcke von 1 MB, deren Adressbereiche sie kennt (`fcScratchHas`); solange `scratchOn`, nimmt `fcAlloc`
  von dort. Jeder Chunk und der Rest jeder Runde (RegisterTargets, die Feldhelfer - je Feld -, TArgTables, die Einheiten der Texte) laufen darauf
  (`fgOnScratch`), auch die Flusszustände und `FG_TMP` (eine eigene Scratch-Arena); danach wird sie geleert. Eine Liste oder ein Dictionary der Arena
  des Kontexts wächst dort auch, wenn die Scratch-Arena an ist (`fcAllocBeside`), ein neuer Text-Schlüssel eines solchen Dictionarys wird dorthin kopiert.
  Was spätere Chunks und Runden lesen, legt `FG_PERM`/`fgPermIn` (die Caches von support.c: `fcScratchPause`) in der Arena des Kontexts an: Funktionen,
  Klassen, Selektoren, die dekodierten Chunks, die Caches der Klassen, CAbi, Einheiten, Strings, Spezialisierungen, Interface-Dispatcher, Natives,
  die faul gebauten Tabellen, die C-Signatur einer Funktion.
* **`FORGE_ARENA_POISON=1`**: kein Block der Scratch-Arena wird wiederverwendet, jeder wird zurückgegeben und gesperrt (`madvise` + `mprotect(PROT_NONE)`,
  ohne POSIX mit 0xA5 gefüllt); ein Wert der Scratch-Arena, der in eine Liste oder ein Dictionary des Kontexts kommt, bricht mit der Stelle ab. Die
  Konformanz `native` (Release, Debug, `--split on`) und Docking, UI, Scene3D, Http, ember und spark laufen darin sauber.
* **Das C nicht doppelt**: der Text jeder Funktion in eigenem Speicher (`FgFunc.codeOwned`, ersetzt statt in der Arena gestapelt, frei, sobald die
  Datei ihn hat); der Text des Programms bleibt in seinem Puffer (keine Kopie in die Arena); der Split schneidet seine Teile darin aus (eine 0, wo eine
  Marke beginnt), läuft auf der Scratch-Arena und legt die Bytes jeder Einheit in eine temporäre Datei (`FgSplitUnit.spill`), die der Build an ihren
  Platz kopiert (`fgSplitUnitWrite`).
* **Tokens**: in eigenem Speicher (`fcTokenizeHeap`), die einer Quelle gehen, sobald sie geparst ist.
* **`#line` ohne Dateinamen**, wenn das `#line` davor dieselbe Datei nannte (der letzte Durchlauf jeder Datei, mit den Resets von `ResolveLineResets`,
  nach dem Split); eine Bedingung (`#if`...`#endif`) oder ein `#include` vergisst die Datei. Geändert sind nur diese Zeilen (geprüft: jede Zeile, die
  angenommene Datei nachgespielt); die Zeilentabelle von gcc bildet jede Adresse auf dieselbe Datei und Zeile ab. spark: 401 414 Zeilen kürzer,
  das C (geteilt) 68,4 → 53,9 MB.

Das erzeugte C ist in den Schritten 1, 2 und 4 Byte für Byte gleich (die 559 Programme der Konformanz `native` in Release, Debug und `--split on`;
spark mit und ohne `--quick` und geteilt, Docking auch geteilt, UI, Scene3D, Http, ember).

| Programm (nur das C, `--toolchain files`) | forge-c Spitze clippy | nachher | Zeit bis das C fertig ist clippy | nachher |
|---|---:|---:|---:|---:|
| spark (ohne `--quick`) | 1 709 MB | 568 MB | 53,4 s | 51,8 s |
| spark (`--quick`) | 1 709 MB | 569 MB | 53,1 s | 51,3 s |
| spark (`--quick --split on`, wie ein Build mit einem Compiler) | 1 984 MB | 676 MB | 53,0 s | 52,1 s |
| Docking | 394 MB | 222 MB | 5,0 s | 4,9 s |
| UI | 273 MB | 163 MB | 2,9 s | 2,9 s |
| ember | 285 MB | 149 MB | 5,0 s | 4,5 s |
| Http | 92 MB | 70 MB | 0,8 s | 0,7 s |
| Scene3D | 69 MB | 60 MB | 0,3 s | 0,3 s |

**Wo spark jetzt steht** (`--quick --split on`, VmRSS/VmHWM): nach dem Frontend 251 MB (Arena 241: geparst 32, Resolver +47, Typprüfer +114, Compiler
+48); der Fixpunkt +114 MB (Arena +53, davon die dekodierten Chunks 24; die Texte der Funktionen 37 MB; vorher +1,17 GB), die Spitze einer Runde
+76 MB darüber (der größte Chunk, `MainWindow.fxml`: 38 MB `FG_TMP`, 17 MB Flusszustände - meist Zeilen, die der erste Durchgang formatiert und
verwirft); der Zusammenbau bis 676 MB (der Text des Programms 49 MB, die Analyse des Splits - `psScan` mit einer Namensmenge je Element, ~80 MB -,
die Helfer und Dispatcher im Kopf ~80 MB in der Arena). Ohne Split 569 MB.

**Was noch fehlt bis unter 100 MB**: das Frontend allein braucht 251 MB, bevor der Generator beginnt - unter 100 MB geht es nur mit einem Frontend, das
seinen Speicher nach dem Compiler abgibt (Schritt 3) *und* kleiner ist: der Typprüfer (+114 MB, sein Zustand - `FcTC`, `FcST`, die Ausdruckstypen -
ist nach `fcTypeCheckRun` tot; er schreibt nur in `resolved` und die Diagnosen) und der Resolver (+47) auf einer Scratch-Arena wie der Fixpunkt,
geprüft mit `FORGE_ARENA_POISON`. Schritt 3 selbst (das Frontend nach dem Compiler frei): der Compiler legt Zeiger in den AST und seine Texte ab
(Namen, `rc->decl`, Attribute, Einheiten der Konstanten, Typen der Extern-Signaturen) - sie müssten kopiert werden (Lexeme in die Arena des
Kontexts, `decl` durch die zwei Felder ersetzen, die der Generator liest); −~200 MB im Generator. Im Generator: der Split ohne die Mengen je Element
und ohne den ganzen Text (die Einheiten aus den Funktionstexten), die Helfer des Kopfs auf der Scratch-Arena, der erste Durchgang eines Chunks
ohne formatierte Zeilen.

### Größe des erzeugten C und Übersetzungszeit (09.12.2026)

Der native Build von spark dauerte unter Windows mit MSVC `/O2` 30-90 Minuten; das C (75,5 MB, 2,20 Mio. Zeilen) bestand zu zwei Dritteln aus den
übersetzten fire-Funktionen, und einzelne waren riesig. Ohne Änderung des Verhaltens (dieselben Anweisungen in derselben Reihenfolge):

1. **`#line` nur, wo sich die fire-Zeile ändert**, die Instruktion als Kommentar nur im Debug-Build ("Zeilen des Programms im C").
2. **`FIRE_UW(U1)`** statt `if (FIRE_UNLIKELY(g_unwind.active)) goto U1;` ("Ausnahmen").
3. **Teilfunktionen** großer Funktionen ohne Schleife (eigener Abschnitt).
4. **Kürzerer Prolog**: `FIRE_STACK_GUARD(r)`, `FIRE_POLL_GUARD(r)`, `FIRE_SELF_GUARD(self, r)` (fire_rt.h) für die Wächter am Eingang; `(void)x` für
   die Stack-Slots, die skalaren Schatten und `AL` nur, wenn der Code die Variable nicht nennt.

| spark (`--toolchain files`, nur das C) | vorher | nachher |
|---|---:|---:|
| `fire_program.c` | 75,5 MB, 2 204 126 Zeilen | 51,5 MB, 852 186 Zeilen |
| die fire-Funktionen (mit ihren Teilen) | 48,6 MB | 24,8 MB |
| nach Schritt 1 / 2 / 3+4 | | 29,5 / 25,9 / 24,8 MB |
| größte C-Funktion | 849 KB (fxml-Konstruktor) | 260 KB (`Circuits.Symbols.Create`; der Konstruktor: 28 Teile zu ~12 KB) |
| `--split on`, alle Einheiten | 104,4 MB | 85,5 MB |
| gcc 13 `-O2`, alle Einheiten mit fire-Funktionen (CPU-Zeit, nacheinander) | 1 354 s (56 Einheiten) | 1 225 s (50 Einheiten) |
| gcc `-O2`, die Einheit mit dem fxml-Konstruktor (dieselben 289 Funktionen) | 74,6 s | 34,7 s |

Für gcc zählt die Menge der Anweisungen, nicht die der Zeichen: Schritt 1 allein (75 → 56 MB) machte gcc nur um ~7 % schneller. Was gcc und MSVC
überproportional kostet, sind riesige Funktionen - dort helfen die Teilfunktionen (die Einheit des Konstruktors: 75 → 35 s). Die größten
verbliebenen Funktionen haben Schleifen (`Circuits.Symbols.Create` 260 KB, `UI.CircuitView.DrawElement` 112 KB, `SparkApp.Player.Step` 82 KB) und
bleiben ganz, damit ihre Variablen in Registern bleiben.

### Ohne Optimierung: gcc/clang `-O0` und TinyCC (15.12.2026)

Ein C-Compiler ohne Optimierer (Debug-Builds, `--quick`, TinyCC) ruft jede kleine `static inline`-Funktion der Runtime wirklich auf und reicht das
16-Byte-`Value` über den Speicher (Store-Forwarding-Stalls). Callgrind auf dem erzeugten C: `fire_IntU`, `fire_Int1`, `leafAlive`, `leafOf`, `objAt`,
`objFields`, `isRef`, `scopeList`, `UndefU` und `fire_spNow` waren die häufigsten Aufrufe. `always_inline` brachte nur 10-36 %; Makros mehr.

1. **Makros statt Funktionen (`FIRE_UNOPT_MACROS`, fire_rt.h).** Gilt für TinyCC (`__TINYC__`) und gcc/clang mit `__NO_INLINE__` (das setzt der
   Compiler bei `-O0`); nicht für C++ und nicht für MSVC. Dieselben Ausdrücke, direkt hinter der jeweiligen Funktion: `fire_IntU`/`fire_Int1`/
   `fire_FloatU`/`fire_Float1`/`Bool`/`Undef`/`UndefU`, `isRef`, `arrOf`, `objFields`, `objAt`, `objAtP`, `scopeList`, `leafOf` (nicht mit
   `FIRE_THREADS && FIRE_NO_GIL`), der Stack-Zeiger des Eingangswächters (`FIRE_SP()`, x86-64) und am Dateiende die Makros, die ihr Argument
   zweimal auswerten (`leafAlive`, `leafAliveP`, `leave`). Mit Optimierer (`-O1` und höher) sind die Makros nicht da: das C und das Ergebnis von
   `-O2` sind unverändert. `-DFIRE_NO_UNOPT_MACROS` schaltet sie aus (zum Eingrenzen).
2. **Globale des Hauptprogramms bleiben C-Zahlen.** `LoadGlobal`/`StoreGlobal`/`StoreGlobalPop` waren nicht "skalar-bewusst" und machten aus jeder
   Zahl auf dem Operandenstack erst ein `Value`; sie berühren nur ihren Slot, also bleiben die Schatten der anderen Slots stehen
   (`ScalarAware` in `cppgenerator3.c`; das veraltete Schatten-Bit des geschriebenen Slots wird gelöscht). Betrifft Skripte und alles auf der obersten
   Ebene (so sind `tests/bench` geschrieben).

Kernzeit der Benchmarks aus `tests/bench/compare` (Problemgrößen /5, ms, Median von 3, beide Spalten mit dem Stand vor und nach den zwei Änderungen; `loopf`... `methodf` sind dieselben Programme in einer Funktion; Rechner mit ~15 % Rauschen; TinyCC 0.9.27 ignoriert `-O2`):

| Benchmark | gcc -O0 vorher | nachher | TinyCC vorher | nachher |
|---|---:|---:|---:|---:|
| fib | 109 | 92 | 89 | 89 |
| loop | 650 | 129 | 1209 | 128 |
| float | 184 | 81 | 375 | 81 |
| array | 1951 | 503 | 3602 | 1720 |
| list | 1735 | 798 | 3153 | 1858 |
| alloc | 754 | 441 | 1259 | 830 |
| method | 619 | 264 | 1303 | 562 |
| lambda | 1244 | 716 | 2376 | 1560 |
| string | 908 | 550 | 1559 | 1158 |
| loopf | 102 | 106 | 104 | 106 |
| arrayf | 1496 | 502 | 2585 | 1704 |
| floatf | 81 | 82 | 81 | 82 |
| methodf | 489 | 263 | 922 | 545 |

Zum Vergleich gcc `-O2` (unverändert): fib 35, loop 30, float 35, array 114, list 264, alloc 118, method 32, lambda 368, string 139. Der Rest der `-O0`-Kosten verteilt sich auf das Innere der Runtime (Allokation und Zerstören, Strings, Listen,
Lambdas); Schleifen in Funktionen mit lokalen Zahlen (`loopf`, `floatf`) liegen schon nahe an -O0-C von Hand.

Bewusst nicht gemacht (Semantik oder Wirkung): das wiederholte `leafAlive` je Feldzugriff bleibt (ein Destruktor kann `self` zerstören); der
Array-Schreibpfad nutzt den Cache `P2_ok/P2_len/P2_d` des Lesepfads nicht (im Handversuch -12 % bis -23 %, bräuchte aber ein erneutes Laden nach dem
langsamen Pfad `aset_g`); Falten konstanter Divisoren (`% 7`; ~10 % auf Schleifen, bräuchte Konstantenverfolgung je Slot); `arrPackedAt` je
Elementtyp spezialisieren; `TF.fn`/`TF.line` je Label nur einmal schreiben (13 -> 5 Stores, in der Messung ohne Wirkung); MSVC (`__forceinline`,
`/Ob1` im Debug-Build) - dort ist nichts messbar gewesen, die Entscheidung liegt beim Besitzer.

**Nachtrag 18.12.2026 (Teil 4).** Callgrind unter TinyCC zeigte als nächste Aufrufe die Zähltests `retainQ`/`releaseQ` (und ihre
Zeiger-Formen `retainP`/`releaseP`), `adoptP`, `hoistFromP`, `claimToListP`, `truthyP`, `lnot`, `lamOf`/`lamOn`, `objTArgs`, `poolMark` und
`arrPackedAt`. Sie haben jetzt unter `FIRE_UNOPT_MACROS` ebenfalls Makros; der Test steht nur einmal im Quelltext (`FIRE_RETAINQ_`,
`FIRE_ADOPTP_`, `FIRE_PACKED_I64_OK_` ..., die Funktion benutzt dasselbe Makro). `arrPackedAt` hat als Makro nur den Fall `int64` (der Elementtyp
ist im erzeugten Code eine Konstante; die anderen gehen in die Funktion), `lnot` nur den Fall `bool`. Zwei Funktionen bleiben bewusst, wie sie
waren: `truthyP` und `lnot` mit dem Test vorn hätten unter gcc `-O2` anders inlinen lassen (list +5 %, listint +1 % Instruktionen); das Makro
ruft dort die unveränderte Funktion. Callgrind (kleine Größen, Instruktionen vorher/nachher): TinyCC list -13 %, lambda -21 %, lambdafn -19 %,
array/arrayfn -10 %, listint/listfn -6 %, string -6 %, alloc -3 %; gcc `-O0` list -17 %, lambda -18 %, lambdafn -20 %, array/arrayfn -13 %,
listint/listfn -8 %, string -4 %; gcc `-O2` auf die Instruktion gleich. Offen bleibt das größte Stück unter TinyCC: 0.9.27 kopiert jedes
16-Byte-`Value` (Zuweisung, Argument, Rückgabe) mit einem Aufruf von `memmove` - 12-25 % der Instruktionen; dagegen hülfe nur ein anderer Code
für Wertkopien im Generator.

**Nachtrag 18.12.2026: `foreach` über eine `List<T>`, die die Funktion selbst anlegt.** Das Element von `foreach` kommt aus `GetCurrent`,
einer generischen Methode; der Generator kannte es nur als `any`. Legt die Funktion die Liste selbst an (`new List<int>()` mit `int`, `float` oder
`bool`, die Klasse `List` des Prelude und nicht eine abgeleitete), merkt sich der Typ des Slots die Typargumente (`ExactObjType`, Bits 24-30 des
Typs; `JoinTypes` vergisst sie, wenn zwei Wege verschiedene haben). `GetEnumerator` auf so einer Liste gibt einen ebenso genauen `ListIter`,
und `GetCurrent` darauf ist eine Zahl, die `undefined` sein darf (`RemoveAt` lässt `undefined` zurück, `Add(undefined)` auch): `int` mit
`CutBit`, `float`/`bool` nullable. Die Summe `total + v` zweier solcher Ints ist wieder ein Int des Programms (`cppgenerator6.c`), `total` bleibt
eine C-Zahl. Kein Prüfen und kein Umwandeln - das Verhalten ist das der VM (Fälle 5548/5549: gemischte, abgeleitete, wachsende, schrumpfende,
zerstörte Listen, `undefined`-Elemente, Ausnahmen; 5550: das C). Listen aus Parametern, Feldern und Rückgaben bleiben `any`: dort kann eine
rohe `List` stehen, in der ein String liegt (die VM gibt dann `"1b"`). Ob der Laufvariablen dort der Typ `T` zusteht (prüfen wie `T x = e` in
VM und nativ, oder nur nativ wie `l[i]` nach SPEC 5.8.1), ist eine offene Frage der Spezifikation.

**Nachtrag 19.12.2026: die Laufvariable über jede `List<T>` ist ein `T` (Entscheidung des Besitzers, Option (a)).** Die offene Frage oben ist
entschieden: über einen Ausdruck, dessen statischer Typ den Elementen einen Typ `T` gibt, der nicht `any` ist (`List<T>`, `IEnumerable<T>`, eine
abgeleitete Liste, eine eigene Klasse mit `IEnumerable<T>` - aus Parameter, Feld, Rückgabe oder lokaler Variable), geht jedes Element in die
Laufvariable wie in `T v = element` - dieselbe Prüfung in VM und nativ, dieselbe Ausnahme und Meldung („Variable 'v' is an int, not String."),
`undefined` geht durch wie in `int v`, ein zerstörtes Objekt ebenso (Aufzählen gibt tote Elemente ohne Ausnahme, SPEC 2.5; die Klassenprüfung
trägt dafür die Marke `\x08` vor ihrer Spec, VM und Generator lassen ein totes Objekt durch) (SPEC 5.8, TYPES.md, DECISIONS 19.12.2026). Umgesetzt im Bytecode, also für beide gleich: der Typprüfer legt
die Prüfung unter die Anweisung (`GuardForeachVariable`), der Compiler gibt sie nach `GetCurrent` aus (`EmitForeachGuard`: `GuardTop` mit der
Einheitenforderung des Typarguments - `int`/`float` ohne Einheit wie ein Parameter `int x` -, sonst `GuardTopType`). Für den Generator ist ein
Wert nach einem `GuardTop` eines nullbaren `int`/`float` ohne Einheit jetzt eine solche Zahl oder `undefined` (`DeclaredResultType`: Int mit
`CutBit`), nicht mehr unbekannt; `total + v` bleibt so eine C-Zahl (ein Test der Art je Element, `guardSlotV` nur im seltenen Fall; mit dem
früheren `guardSlot(&s1, ...)` hielt gcc -O2 den Slot im Speicher, und listparam brauchte trotz weniger Instruktionen anderthalbmal die Zeit). Das gilt
für jede lokale Variable `int x = einAny` ebenso. Steht im Slot schon eine solche Zahl (die `List<int>`, die die Funktion selbst anlegt, Nachtrag
oben), entfällt der Test (`GuardTopProven` auch für nullbare Deklarationen). Nebenbei behoben: die VM gab `new Inner<T>()` im geerbten Code einer
Klasse `class D : Box<int>` kein `int` (sie nahm die Typargumente des Objekts selbst, nicht die, die seine Klasse der Basis gibt) - nativ war es
richtig; damit war `ListIter` einer von `List<int>` abgeleiteten Liste in der VM ein `ListIter<any>` (Fall 5557). Fälle 5552-5556, 5558; 5548/5549
werfen jetzt bei der rohen Liste mit String. Messung: docs/BENCHMARKS.md „Teil 5".

## Stand

Übersetzt wird eine Teilmenge der ISA:

* Konstanten (Int/Float/Bool/Char/String/Undefined, mit Einheit), `Pop`/`Dup`/`Swap`
* Lokale und globale Variablen, Blockscopes, verschmolzene Instruktionen (`StoreLocalPop`, `JumpIfNotLt`, `ArithLocalConstPop` ...)
* `+ - * / %`, Bit-Operationen, Vergleiche, `&&`, `||`, `!`, `if`/`while`/`for`/`do`, `break`/`continue`
* Statische Methoden (inkl. Rekursion), `print`
* **Objekte**: Klassen mit Feldern und Feld-Initialisierern, Konstruktoren (inkl. `base(...)`), Methoden mit virtuellem Aufruf,
  `base.Methode()`, statische Felder, Vererbung, Destruktoren (abgeleitete Klasse zuerst), **Ownership** (SPEC 2): Besitz durch Scopes und
  Objekte, Kaskadenlöschung beim Verlassen eines Scopes und bei `return`, Übergabe eines zurückgegebenen Objekts an den Aufrufer
* Einheiten: Rechnen und Vergleichen **gleicher** Einheiten
* Float-Genauigkeit 32 oder 64 Bit (`#floatwidth`, `-f`), identisch zur VM

* **Strings** (UTF-16 wie in der VM): Konstanten, `+` mit allen Wertarten (inkl. `ToString()` von Klassen), `$"{x:F2}"` (Formate `X`, `D`, `B`, `F`),
  `.Length`, Indexierung, alle Methoden von `string` (`IndexOf`, `LastIndexOf`, `Substring`, `CharAt`, `Contains`, `StartsWith`, `EndsWith`,
  `ToUpper`, `ToLower`, `Trim*`, `Replace`, `Split`, `PadLeft`, `PadRight`) und von `char`
* **Arrays und Puffer**: `new T[n]`, Literale, Zugriff und Zuweisung, `++` auf Elementen, `length`, verschachtelte (gezackte) Arrays,
  `byte[]`, `foreach` über Arrays, Index-Methoden von Klassen (`GetIndex`/`SetIndex`) und damit `List` aus dem Prelude; als Teil des Besitzmodells
  (SPEC 2.5): `TakeLocal()`, `TakeUpwards()`, `TakeGlobal()`, `TakeTo(obj)`, `delete x`, `DestroyedException`

* **Lambdas**: `func (x) => ...`, Kurzschreibweisen, Captures als Kopie (SPEC 4.2.1), `on`-Ziel, verschachtelte Lambdas, Signaturprüfung
  (`lambda<...>`), Einheitenprüfung (`CheckUnit`). Ein Lambda ist ein referenzgezählter Wert (Funktionszeiger, kopierte Captures, `on`-Ziel); die
  Captures sind Variablen hinter den Parametern. Standard-Parameterwerte (Methoden, Konstruktoren, Erweiterungen, Lambdas): jeder Standardwert ist eine
  eigene Funktion (sie sieht `this` des Ziels, bei einem Lambda dessen `on`-Ziel); der Aufrufer wertet die fehlenden der Reihe nach aus (`adoptV`) und ruft
  dann mit allen Argumenten, der Dispatcher einer Methode mit Standardwerten bekommt dafür die Liste des Aufrufers; ein Lambda trägt `nreq` und `dflt`
  (`callLam` füllt auf). Ein Aufruf aus der Sprache (`callLamU`) eines Lambdas, dessen `on`-Ziel zerstört ist, ist die `DestroyedException` des Objekts, bevor
  der Rumpf läuft (SPEC 4.2; die VM in `OP_Call` ebenso) - ein Ziel in einem anderen Thread geht wie bisher zuerst an `lamCallAtHome`. Was die Laufzeit selbst
  aufruft - der Handler einer Probe (`probeRun`), der Rückruf eines Natives (`fire_cbLam`/`fire_cbCall`) - wird bei zerstörtem `on`-Ziel stillschweigend
  übersprungen (`lamTargetGone`): kein Aufruf, keine Ausnahme, das Ergebnis `undefined` (ein übersprungener `changing`-Handler bricht nichts ab); die VM
  geht durch dieselben Funktionen. Die Jobs von `await` und eines Ziels in einem anderen Thread (`callLam`) sind Aufrufe der Sprache und bleiben, wie sie
  sind. (Ausblick: eine Meldung solcher übersprungener Rückrufe kann später kommen.)
  Dasselbe gilt für die Handler, die eine Klasse in fire selbst hält und aufruft (ein Feld `OnClick`, eine Liste von Zuhörern): der Prälude hat dafür
  `Handler` - `Handler.Live(this.OnClick)` (ein `ref`-Parameter) gibt den Handler zurück oder `undefined`, wenn sein `on`-Ziel zerstört ist, und leert
  dann das Feld; `Handler.Prune(liste)` nimmt solche aus einer Liste; `Handler.Alive(f)` fragt nur (`__EnvCall(13)` -> `lamTargetGone`). Die Pakete
  rufen ihre Handler so auf (ui und ui.code, ui.docking, circuits.ui, markdown, filesystem `IO.FileWatcher`, process, http, gpio, wifi, windows,
  ui.host, mcp, ai.agent, i18n, http.pages): ein toter Handler wird übersprungen und beim ersten Mal entfernt, nicht jedes Mal wieder geprüft.
  Was ein Native in C hält (die Rückrufe von windows `Register...`, `IO.FileWatcher` intern), überspringt `fire_cbLam`, entfernt es aber nicht.

* **Ausnahmen** (SPEC 7): `throw` (auch als Ausdruck), `try`/`catch` (nach Typ, `catch (e)`, mehrere Klauseln, `catch` ohne `try`), `finally` auf
  jedem Weg (normal, `break`, `continue`, `return`, Ausnahme, aus dem `catch` heraus), Weiterwerfen, `e.resume(wert)` an der Wurfstelle, auch aus
  verschachtelten Aufrufen heraus. Die Fehler der Sprache sind fangbar: `IndexOutOfBoundsException` (Array, Puffer, Zeichenkette, Methoden von `string`)
  und `UnitMismatchException` (`CheckUnit`, Felder mit Einheit). Eine nicht gefangene Ausnahme meldet die Klasse auf stderr und beendet
  das Programm mit Exitcode 1, ohne Abwickeln - wie die VM.

* **`extern`** (SPEC 8.1.1): eine mit `#extern "lib"` deklarierte Funktion wird als C-Funktion deklariert (`extern "C" ... __asm__("name")`, damit der Name nicht mit der Runtime
  kollidiert) und direkt aufgerufen; die Bibliothek muss beim Übersetzen des C++ dazugelinkt werden (die Zeile der Deklaration nennt sie). Typen: `bool`, `int` (so breit wie
  deklariert, `int[32]` = 32 Bit, sonst Zeigerbreite), `float` (`float[32]` = `float`), `char`, `string` (UTF-8, nach dem Aufruf freigegeben), Zeiger (ein Zeiger auf eine Variable
  bekommt eine Kopie, die danach zurückgeschrieben wird, wie in der VM). Ohne `#extern` (Host-Registrierung in C#) ist die Funktion nicht übersetzbar; `try Name(...)` (Timeouts) auch nicht.

* **Reflection und `probe`** (SPEC 8.13/8.14, `#import "reflection"`): was das Programm per Name erreichen kann, hängt davon ab, welche `__refl_*`-Funktionen es aufruft
  (Stufen, `CppGenerator.Reflection.cs`, siehe "Größe des Programms"): Mitglieder eines Objekts per Name (`Reflect.Get/Set/Has`, Selektoren, Proben) brauchen die Felder und
  Property-Zugriffe der Klassen, deren Objekte es gibt; `Reflect.Call` deren Instanzmethoden, die da sind; `Reflect.New` die Konstruktoren der Klassen in den Tabellen. Die Tabellen
  beschreiben in den Stufen 0-2 jede Klasse, in Stufe 3 die erreichten (gemacht, benutzt, ihre Basisklassen, `[Keep]`, als Literal an die Reflection gegeben); eine weggelassene
  Methode steht nicht darin, nur ihr Name (für den klaren Fehler, siehe "Größe des Programms").
  Die Beschreibungen sind Tabellen (`RfClass`/`RfMember`: die eigenen Mitglieder jeder Klasse; die geerbten liest `rf_visible` aus den Zeilen der Basisklassen, ein abgeleitetes
  verdeckt gleichnamige - dieselbe Liste wie `ReflectionNatives.Members` der VM); `Reflect.Get/Set/Call/New/Has`
  sind erzeugte Funktionen über die Feldhelfer und Dispatcher des Programms - mit denselben Zugriffs-, Einheiten- und Property-Regeln und denselben Fehlermeldungen
  (`ReflectionException`). Für private/protected zählt der Code, der die Bibliothek aufgerufen hat: ein Aufruf einer Methode der Bibliotheksklassen von außen setzt `g_reflCaller`.
  Ein Selektor (`c => c.radius`) trägt seine Mitgliedskette in der `Lam` (`sel`). `probe`/`silence`: ein Objekt mit Proben hat Flag 2 und eine `ProbeNode` (Seitentabelle);
  die Setter-Helfer (`sfo_` = der eigentliche Setter, `sf_` prüft zuerst das Flag) rufen dann `probedSet` - auch die schnellen Wege (direktes
  Schreiben, typisierte C-Felder, direkt aufgerufene Setter) prüfen das Flag und nehmen dann `sf_`, s. "Schmale Felder": `changing`-Handler (ein `false` bricht ab), Schreiben, `changed`-Handler
  bei geändertem Wert, ohne Wiederholung für dasselbe Mitglied. Die Bibliotheks-Prelude hält ihre Objekte selbst (`TakeTo`, `flat`): eine Liste besitzt ihre Elemente nicht, und die Arrays
  nativer Aufrufe sterben mit dem Scope, der sie bekam.
  **Reflection in Tabellen** (forge-c, `gen/reflection.c`, 12/2026): `Reflect.Get/Set/Call/New` und die Proben suchen nicht mehr in je einer Funktion mit einem
  Test je Name oder Klasse (bei spark war `rf_call` eine Funktion von 20 500 Zeilen, `rf_new` 5 300, `rf_get`/`rf_set` je 3 000 - der C-Compiler, besonders msvc
  `/O2`, zahlt für eine solche Funktion weit mehr als für ihre Stücke, und der Split kann eine Funktion nicht auf Einheiten verteilen), sondern in Tabellen mit
  kleinen Funktionen: `kRfAccess` (nach dem Namen sortiert; je Feld- oder Property-Name `rfa_<Name>`, das mit `set` 0 über `gf_` liest und mit 1 über `sf_` schreibt,
  mit der Umwandlung in einen Puffer bei `byte data[]`), `kRfCalls` (nach Name und Zahl der Argumente sortiert; je Eintrag der Verteiler `call_<Name>_<n>` mit
  seiner Form - Argumente, `list`, `caller` - für `rf_invoke` und die Listen der Klassen, für die er eine Instanzmethode bzw. eine statische ist: `kRfCL<i>`,
  gleiche Listen einmal), für `Reflect.New` je Klasse `rfw_<Klasse>` (ein Konstruktor je Zahl der Argumente) im Feld `make` ihrer Zeile `RfClass` (das Feld,
  über das schon die Klassen der Plugins gemacht werden), für die Proben `kRfProbeNames`/`kRfComputed` nach der Nummer der Klasse (Daten statt eines `switch`).
  Gesucht wird binär (`rf_lookup`, `rf_nameCmp`: dieselbe Gleichheit wie `strIs`, die Tabellen sind in derselben Ordnung der UTF-16-Einheiten sortiert; beide vergleichen über `strCmpUtf8` den **ganzen** Namen und seine Länge -
  früher cutte `utf8ToUtf16` den Tabellennamen auf 160 Einheiten, ein Name von mehr als rund 158 Einheiten wurde nicht gefunden, zwei Namen, die sich erst danach unterschieden, hatten denselben Schlüssel; der Sortierschlüssel `FgRfKey` von forge-c ist ebenso ohne Grenze; Fall `tests/cases/native/1237`). Messung (gcc -O2, ein Programm mit `Reflect.Get` auf fünf Namen, 2·10⁶ Aufrufe, Last etwa 4): `fire_program.c` 86 098 -> 85 844 Byte, CPU 0,35 s -> 0,30 s (der Vergleich liest den Namen der Tabelle einmal, ohne den Puffer von 160 Einheiten);
  Bedeutung, Reihenfolge der Prüfungen und Fehlermeldungen sind dieselben. Ein Programm für sich (eine Datei, keine Module, keine Plugins) erzeugt `rf_get`/`rf_set`,
  `rf_call` und `rf_new` mit ihren Tabellen nur, wenn eine seiner Funktionen sie aufruft (die Stufen oben); mit Modulen und Plugins rufen sie die Libraries und
  Plugins, dort bleiben sie immer. Kleiner wurden auch die Tabellen: gleiche Feldtabellen von JSON (`kJsonF`) stehen einmal, der Name der deklarierenden Klasse
  in den Zeilen `RfMember` einmal je Klasse (`kRfN<i>`). spark (`--toolchain files`): `fire_program.c` 75,5 MB -> 74,8 MB, Reflection und JSON 4,45 MB -> 3,72 MB,
  die größte dieser Funktionen 930 KB (`rf_call`) -> 8,5 KB (`rf_invoke`).

* **Zugriffsmodifikatoren** (SPEC 5.7): `private`/`protected` bei Feldern, Methoden, statischen Mitgliedern, Properties und Konstruktoren werden wie in der VM geprüft
  (Debug und Release, nicht `#performance`), der Fehler ist die fangbare `AccessDeniedException` mit derselben Meldung. Was der Generator beim Übersetzen entscheiden
  kann (statische Aufrufe, statische Felder und Properties, Konstruktoren, `base.M()`: er kennt die Klasse des aufrufenden Codes, `Chunk.OwnerClass`), kostet nichts.
  Ist die Klasse des Objekts bekannt (`this`, typisierte Variablen, `new`), gilt das auch für Felder, Methoden und Properties: darf der Code das Mitglied auf jeder
  Klasse benutzen, die das Objekt sein kann (die Klasse und ihre Unterklassen), wird es ohne Prüfung direkt angesprochen - das Feld über den Index, die Methode
  und der Getter/Setter als Funktion (auch die Abkürzung über den `OverloadHint` nimmt nur erlaubte Klassen, die anderen gehen zum Dispatcher); eine verbotene
  Stelle meldet schon der Typprüfer (`TC012`). Nur wo die Klasse nicht bekannt ist (`any`, Reflection), bekommen Feldhelfer (`gf_`/`sf_`) und Dispatcher eines
  irgendwo eingeschränkt deklarierten Namens den Parameter `caller` (die Klasse des aufrufenden Codes) und prüfen je Klasse; alle anderen Namen behalten den
  schnellen Pfad. Der Initialisierer eines statischen Feldes läuft ungeprüft. Ein Parameter mit einem Interface als Typ (nicht `IEnumerable`) hat den statischen Typ
  „ein Objekt einer Klasse, die das Interface implementiert, oder undefined" (die Prüfung am Parameter lässt nichts anderes durch). Ein Aufruf darauf, den alle diese
  Klassen öffentlich implementieren (für die Methoden des Interfaces erzwingt das `E4063`), geht an einen eigenen Verteiler `icall_<Interface>_<Methode>_<n>`: nur
  diese Klassen, ohne `caller` und ohne Prüfung, ohne den Rückgriff auf den allgemeinen Dispatcher (eine Methode, die nur an dieser Stelle gerufen wird, bleibt so
  inline). Er entsteht nur, wo er etwas spart: der Name ist irgendwo eingeschränkt, oder eine Klasse außerhalb des Interfaces hat die Methode auch. Messung
  (gcc -O2, 2·10⁸ Aufrufe `s.F(acc)` über `IShape s`, eine fremde Klasse mit `private int F(int)`): 0,65 s → 0,40 s, so schnell wie ohne die fremde Klasse; wird die
  Methode auch anderswo gerufen (nicht mehr inline), ändert sich nichts messbar (~1,1 s vorher wie nachher).
  Eine Property eines Interfaces (`int Limit { get; set; }`) über einen Wert des Interface-Typs geht an die Feldhelfer `gf_`/`sf_` des Namens, wie jede Property
  eines Objekts unbekannter Klasse (die Klasse des Objekts entscheidet, ihr Getter/Setter ist öffentlich). Ein Interface, das andere erweitert (`interface
  IConnection : IO.IStream`), braucht nichts Eigenes: der Compiler schreibt in die Interface-Liste jeder Klasse (`RuntimeClass.Interfaces`) auch die geerbten
  Interfaces, daraus entstehen die `isof_`-Prüfungen, die Klassen eines `icall_`-Verteilers und die Interface-Listen der Klassenbeschreibungen für Module und Plugins.

* **Eingebaute Umwandlungen**: `string.ToBytes/ToUnicode`, `char.ToByte/ToUnicode`, `byte.ToChar`, `buffer.ToString/ToUnicode/ToUnicodeChar/ToLittleEndian/ToBigEndian` und `buffer.littleEndian`
  (SPEC 8.10; ein Puffer trägt seine Byte-Reihenfolge, die der Maschine wird zur Laufzeit festgestellt) stehen im Dispatcher der Methode, wenn keine Klasse sie selbst deklariert.

* **Bekannte Abweichungen von der VM**: (Beim Verlassen eines `catch` zerstören VM und nativ zuerst die Objekte des Wurfortes, dann die des `catch`: der Scope des `catch` wird erst an der Landestelle verlassen.) Ein Zeiger auf eine lokale Variable (`unsafe`), der die Funktion überlebt, zeigt in der VM
  auf den noch lebenden Scope, nativ ins Leere (wie in C). Eine Methodenreferenz (SPEC 4.2.2) ruft genau die gewählte Überladung über ihr bindendes
  `OverloadHint` (`fgExactFind`, der Switch des Hinweises in `xCallMethod`) - außer wo der Aufruf diesen Switch nicht nimmt: auf einem fire-Thread mit einem
  Objekt, das das Hauptprogramm teilt (der Aufruf geht über den Dispatcher und `globalsCall`), in einem Programm, das eine Methode des Namens auch über Reflection
  ruft, und bei einem Aufruf, der Adressen übergibt (`ref`-Argumente). Dort wählen die Werte die Überladung wie bei einem gewöhnlichen Aufruf; die VM ruft immer
  die gewählte (language/roadmap.md 4.2).

* **`copy` und `flat`** (SPEC 2.4): `flatCopy`/`deepCopy` arbeiten allgemein auf den Köpfen (Klassen-Id, Felderzahl, Felder): kein Konstruktor, die Kopie gehört dem
  Besitzer wie jedes neue Objekt; `copy` kopiert alles Erreichbare einmal (Identitätstabelle `CopyMap`, Zyklen eingeschlossen) und hält die Besitzverhältnisse
  (was einem mitkopierten Objekt gehörte, gehört dessen Kopie, Arrays und Puffer dem Besitzer der Kopie). `obj.feld = copy x` gibt die Kopie dem Objekt
  (`copyOwned`). Als **Argument** (`f(copy x)`) reist die Kopie in der Argumentliste `AL` des Aufrufs wie ein durchgereichter Rückgabewert (`copyArg`/`finishArgs`):
  sie gehört der aufgerufenen Funktion und stirbt mit ihr, außer die Funktion behält sie. (Destruktoren dieser Kopie laufen nach dem Aufruf, nicht davor.)
  So bei jeder Aufrufform: statisch, Instanz, `base`, Konstruktor, nach Typ überladen, benannte Argumente, `await f(x) taking x` (das Präfix markiert
  `taking` wie `copy`). Ein statischer Aufruf eines C-Rumpfs nimmt den direkten Weg nur, wenn `copy`/`flat` auf C-Zahl-Parametern stehen
  (`NumberCopyArgs`); für einen Parameter, der ein Value bleibt, geht er über die Funktion mit Values und `copyArg`. Der Aufruf eines Lambdas kopiert
  in die Zwischenwerte der Anweisung (`copyValue`).

* **Einheiten** (SPEC 3): `Value::unit` ist der Index in eine Tabelle (`g_ud`), die zur Laufzeit wächst: eine Einheit ist ein Exponentenvektor über den
  Basissymbolen des Programms (`g_dimNames`, vom Generator gesammelt und wie in der VM sortiert) und ein Faktor zur Basis; `mm * mm` oder `m / s` legen neue Einträge an
  (gleiche Dimension, Faktor und Anzeigetext = derselbe Index, `unitEq` vergleicht auch verschiedene Indizes mit der Toleranz 1e-12 der VM). Der schnelle Pfad
  (gleicher Index, oder beide ohne Einheit) bleibt unverändert; sonst rechnen `addUnits`/`mulUnits`/... wie `Value.Add` usw.: `500mm + 2m` wird umgerechnet (zwei
  `int` bleiben `int`, die feinere Einheit ist das Ziel), `Unit.Multiply`/`Divide` mit Anzeigetext aus den Symbolen der Operanden (`mm^2`, `km/h`, `kg*m/s^2`, `ms^-1`: `unitCombinedName`). Dazu `value:unit` (`coerceUnit`,
  `int` halb-gerade gerundet), `value!type` (`coerceType`), `is in`, `is of` (je Typname eine erzeugte Funktion `isof_...`), `is from`/`is under` (`isFrom`) und
  `^` (`power`). Unverträgliche Einheiten sind wie in der VM ein nicht fangbarer Fehler (stderr, Exitcode 1). Das Zahlenformat `E` (`1.234568E+004`) kommt
  aus `formatValue`.

* **Properties** (SPEC 8.8): `get_Name`/`set_Name` sind gewöhnliche Methoden. Der Feldzugriff `gf_`/`sf_` entscheidet je Klasse wie die VM: ein echtes Feld der
  Klasse gewinnt, sonst wird der Getter/Setter aufgerufen (dessen Ergebnis gehört der Liste des Aufrufers, darum bekommen die Helfer von Namen mit Property
  die `OwnList*`). Hat jede Klasse, die ein Objekt bekannten Typs sein kann, dieselbe Property (und kein Feld des Namens), ruft der Generator ihren Getter/Setter
  direkt (ohne Klassen-Switch). Ein Setter ohne Getter (und umgekehrt) und die Adresse einer Property sind Laufzeitfehler wie in der VM. Statische Properties
  rufen `GetStaticField`/`SetStaticField` direkt.

* **Operator-Überladung** (SPEC 5.11): überlädt irgendeine Klasse des Programms `operator+` usw., gehen alle Operationen dieses Operators durch einen erzeugten
  Wrapper `ov_...(a, b, list)`: ein Objekt als linker Operand mit dieser Überladung ruft sie über den Dispatcher der Methode auf (das Ergebnis gehört der
  Liste des Aufrufers), sonst gilt die eingebaute Operation (`==` auf Objekten ohne Überladung: Identität). `==` und `!=` sind getrennte Überladungen wie in
  der VM. Programme ohne Überladung eines Operators behalten den schnellen Pfad. `[]` läuft schon über `GetIndex`/`SetIndex`.

* **`ref`-Parameter** (SPEC 5.4.2): der Aufrufer übergibt einen Zeiger auf die Variable (`PtrV(&B3_0)`), das Feld (`fp_name`) oder das
  Array-/Puffer-Element (`addressOfIndex`); der Parameter liest und schreibt durch ihn (`ptrRead`/`ptrWrite`, der Speicher zählt mit). Eine Variable,
  deren Adresse genommen wird, ist ab dann im Speicher (nur diese Funktion wird langsamer). Eine Methode ohne `ref` an derselben Stelle bekommt den
  Wert: bei bekanntem Ziel setzt der Aufrufer `ptrRead`, beim virtuellen Aufruf der Dispatcher (`derefArg`).

* **Threads** ([fire – Multithreading-Design](THREADING_DESIGN.md)): ein Programm mit `fire`, `leave`, `terminate`, `sync`, Actors oder `catch threads/terminate` bekommt `FIRE_THREADS` (Binary mit
  `-pthread` linken; nur auf Hosts, nicht auf Embedded-Zielen). Jeder Fire-Thread ist ein echter `std::thread`. **Auf posix und Windows laufen die Threads auf allen Kernen
  zugleich** (`FIRE_NO_GIL`, der Standard dort; docs/ROADMAP_TASKS.md Schritt 1): jeder Thread besitzt seine Objekte, die Slot-Tabelle besteht aus Segmenten, die sich nie
  bewegen (freie Slots je Thread), die Tabellen der Threads haben je einen Mutex, Strings werden an der Thread-Grenze kopiert (`strCross`; was in den geteilten Bereich geht,
  zählt atomar, `R_SHARED`), die Globals schützt eine Lese-/Schreibsperre (`DomLock`: das Hauptprogramm hält die Schreibseite, solange es läuft; ein Thread nimmt die Leseseite
  bei der ersten Berührung des geteilten Bereichs und gibt sie am nächsten sicheren Punkt zurück; eine Sektion schreibt allein), und die Natives eines Pakets laufen unter einem
  Lock je Paket (`"threadSafe": true` im Manifest: ohne). Für ein Native hält ein Thread die Leseseite nur, wenn ein Argument in den geteilten Bereich führen kann
  (`fire_natBegin`/`fire_natArg`; sonst gibt er sie vor dem Aufruf ab, wenn er nur Zahlen der Globals gelesen hat) - ein langes Native hält das Hauptprogramm nicht auf;
  die Reihenfolge ist Sperre der Globals vor Sperre eines Pakets (THREADING_DESIGN 7, ROADMAP_TASKS 1f). Ebenso ein Programm aus Modulen (linkage `static`/`shared`,
  `FIRE_MODULES=1`, Plugins): jedes Modul ist für sich gebaut (und über Programme hinweg im Cache), keines kann die Pakete für die anderen nummerieren - die Sperre eines
  Pakets ist deshalb die der Laufzeit nach seinem Import-Schlüssel (`FIRE_PKG_ENTER(FIRE_PKG_NAMED(<modul>fire_pkgL[i], "pkg:io"))`: der erste Aufruf eines Moduls sucht sie
  in der Tabelle `g_pkgLocks` - `fire_pkgLockIndex` unter `g_registryM`, ein Eintrag je Schlüssel, der sich nie bewegt - und merkt sich ihre Nummer in einem Wort des Moduls,
  `static fire_atomic32 fire_pkgL[n]`); `fire_shareGlobals` des Programms teilt beim ersten `fire` die Globals und die statischen Felder aller Module (das Programm kennt
  sie aus den Bedürfnissen der Module); TinyCC hat mit den Modulen dieselben Slots auf einem Schlüssel von pthreads wie mit einer Datei (`FIRE_TLS_EMULATED`; der Schlüssel
  einmal im Programm, `FIRE_ONCE` mit `FIRE_SPLIT`). Was die Laufzeit beim ersten Gebrauch nummeriert, ist ohne die GIL unter `g_registryM` (die Deskriptoren der
  Feldzeiger, `fieldPtrId`; die alte Tabelle bleibt, ein anderer Thread kann sie lesen), ein Plugin registriert sich unter `g_pluginM` (sein `init` danach, ohne die Sperre).
  Die **DLLs von Windows** (`FIRE_DLL`: linkage `shared` mit MinGW) laufen ohne die GIL und **mit Tasks** (seit 22.11.2026; vorher ein System-Thread je
  fire-Thread): die Funktionen von fire_rt.h stehen (`static inline`) in jeder DLL, aber die Daten des Schedulers sind die der Runtime-DLL (`FIRE_RT_DATA`:
  `g_sched`, `g_homeState`, ...), und was je System-Thread sein muss - der laufende Task (`fire_curTask`), der Worker (`g_worker`), die eigene Koroutine des
  Workers (`fire_coro_selfCtx`) - sind Slots eines Blocks je Thread in der Runtime-DLL (`FIRE_TLS_DLL`, fire_platform_win32.h: `fire_dllSlots()`, exportiert;
  `__declspec(thread)` lässt sich nicht importieren, und eine Variable jeder DLL wäre eine andere - ein Task, den der Code einer DLL weggeschaltet hat, ginge mit
  den Zeigern einer anderen weiter). Das ist `FIRE_TLS_EMULATED` wie unter TinyCC, mit den Slots aus der DLL; der Zustand eines Strangs ist der des Tasks
  (`FIRE_TASK_STATE`, `fire_tl()` je Funktion einmal). Die Fibers von Windows (`SwitchToFiber`) sind Sache des Systems, nicht einer DLL. Mit der GIL oder TinyCC
  bleibt es beim System-Thread je fire-Thread und dem Block `fire_tl()` der Runtime-DLL. Die Sperren, Tabellen und Zähler ohne die GIL
  (`g_registryM`, `g_pkgLocks`/`fire_pkgLockIndex`, `g_pluginM`, `g_targsM`, ...) sind Daten und Funktionen der Runtime-DLL (`FIRE_RT_DATA`/`FIRE_RT_FN`).
  **Mit der GIL** - auf den Zielen mit eigenem Scheduler (dos, win16, wasm), FreeRTOS und mit `FIRE_GIL` (seit 22.11.2026 nicht mehr in Debug-Builds, siehe "Debug-Builds") - läuft aller fire-Code unter **einer globalen Sperre**, einem fairen Ticket-Lock: ein Thread gibt sie nur beim Warten (`sync`, `process`, Sektionen) und
  an sicheren Punkten ab (Schleifen-Rücksprung, Funktionsanfang, alle 4096 Stationen ein `gilYield`). Die Abgabepunkte der GIL sind ohne sie die Stellen, an denen das
  Hauptprogramm und die Pakete ihre Sperren abgeben. Zustand eines Ausführungsstrangs (`g_unwind`, `g_handlers`, `g_pending`, Temporärpool, `g_globalOwn`, `g_reflCaller`)
  ist `thread_local`. Der Test "ThreadSanitizer: die Thread-Faelle ..." baut alle Thread-Fälle mit `-fsanitize=thread` (`FIRE_TEST_GIL=1`: mit der GIL).
  Der Rumpf eines `fire`-Blocks ist eine eigene Funktion (`FuncKind.FireBody`, wie das Hauptprogramm: eigener globaler Scope `OG`); die Globals des Hauptprogramms (Slots unterhalb
  `globalSlotCount`) sind die geteilten `G{n}`, die Slots dahinter (Erfassungen und Variablen des Blocks) Variablen des Threads `T{n}`. `taking x` kopiert **im Aufrufer**:
  `takeCopy` = `DeepCopier` im Modus `taking` (nur der eigene Besitzbaum, sonst Abbruch "taking rejected"; Lambda/Zeiger im Graphen ebenso; Arrays und Puffer werden mitkopiert).
  Vorher prüft `takingNoCopyFree` alle Erfassungen auf `[NoCopy]` (`noCopyFree`: die Entdeckungsphase des `DeepCopier`, ohne zu kopieren) - eine `ArgumentException`, der Thread
  startet nicht; ebenso `postJob` (die Objekt-Argumente von `fire global`, vor dem Einreihen) und `syncValue` (`syncNoCopyFields` geht den Weg von `syncFields`, ohne zu schreiben).
  Die Kopien reisen in einer Liste (`travel`) und gehören dem globalen Scope des Threads; sie tragen Flag 16 (am Ende des Threads läuft ihr Destruktor nicht, was der Thread selbst
  darin angelegt hat wird zerstört) und - die Wurzel - Flag 32 samt Eintrag in `g_originOf`/`g_copiesOf` (der Original-Zeiger für `sync`; ein zerstörtes Original gibt `undefined`).
  `sync`/`sync flat` (Fall A/B/C, Arrays elementweise neu, Puffer kopiert) arbeiten auf den Feldern gleicher Klasse.
  `leave`/`terminate` sind **keine Ausnahme, aber laufen wie eine**: `g_unwind` mit `UW_LEAVE`; kein `catch` passt, ein `finally` läuft (Abschluss 4), Landeplätze und
  `EndFinally` kennen es. Ein Thread endet damit ohne Rest; `terminate(v)` setzt (erster Aufruf gewinnt) ein globales Signal, jeder Thread bemerkt es am nächsten sicheren Punkt oder
  Warten. Das Hauptprogramm führt danach `catch terminate(v)` aus, wartet auf alle Threads (und bedient dabei deren Sektionen und Ausnahmen, `mainFinish`) und zerstört erst dann
  seine Globals; `terminate(n)` mit einer Zahl ist der Exitcode. Eine unbehandelte Ausnahme in einem Thread wickelt ihn ab (seine Scopes und sein globaler Scope werden wie immer abgebaut, die Destruktoren laufen - auch die der `handover`-Objekte) und geht danach,
  ohne Besitzer (`g_exitExc`, `threadEntry`; Strings und was ihr gehört wie bei `await on`: `replyCrossTree`), an das Hauptprogramm: der passende `catch threads(...)`-Handler besitzt sie in seinem Scope (`excCatch`,
  `deliverThreadExceptions`) und sie stirbt mit ihm; sonst Meldung, Abbau wie bei einer nicht gefangenen Ausnahme (`fire_failEnd`) und Exitcode 1.
  **Actors**: ein Actor-Objekt hat Flag 8 und eine Mailbox (Seitentabelle); jeder Dispatcher heißt dann `direct_...`, `call_...` stellt für einen Actor eine Nachricht
  (Thunk `msg_...`, Argumente referenzgezählt) in die Mailbox, `process`/`try process` führt eine aus (blockierend: Warten ohne GIL).
  **Globals** (THREADING_DESIGN 7): ab dem ersten `fire` gehört alles, was der globale Scope des Hauptprogramms besitzt, zum geteilten Bereich (Flag 64, `link` hält ihn aktuell).
  Ein Thread liest direkt; eine Zuweisung an ein Global, ein Feld/Array-Element/statisches Feld des Bereichs und der Aufruf einer Methode eines Objekts des Bereichs laufen in einer
  **Sektion** (`SectionScope`): Anmeldung in der Warteschlange, Warten (ohne GIL), bis das Hauptprogramm sie an einem sicheren Punkt (wie `#globaljobs` sagt; bei `sync`/`#nosync` erst bei `sync globals`) erteilt;
  es wartet dann, bis sie endet. `sync global { }` ist `sectionEnterOp`/`sectionExitOp`, `fire global { }` ein Auftrag (`postJob`, Objekt-Argumente als Kopie), den das
  Hauptprogramm auf seinem Strang mit den echten Globals ausführt (eine Ausnahme darin geht, wenn der Auftrag zu Ende ist, an `catch threads`: `jobUnhandled`, `runJob`).
  Ohne die GIL (seit 22.11.2026, `drainQueue`): das Hauptprogramm lässt für die Sektionen, die es bedient, die Globals einmal los (nicht je Sektion,
  `g_mainOut`); solange nimmt ein Thread, der die nächste Sektion verlangt, sie selbst (`g_sectServing`, `fire_sectionGrantedAway`) und liest die
  Globals, ohne auf den nächsten sicheren Punkt des Hauptprogramms zu warten. Nicht `fire_awayBegin`: "weg" liefe der Aufruf einer Methode eines Objekts der Globals
  im Thread statt als Auftrag im Hauptprogramm (eine andere Meldung in native/2410). Höchstens `FIRE_DRAIN_MS` (2 ms) am Stück; danach bedient die Schleife des
  Hauptprogramms ebenso lange keine (`g_drainRest`; ein Warten - `Sleep`, `sync globals`, das Ende - bedient sofort), ein Thread, der ohne Pause Globals
  schreibt, bekommt so die halbe Zeit. Vorher kostete jede Schreibung eines Threads in einer Schleife vier bis fünf Schlaf-/Weckvorgänge des Kerns (die Leseseite
  erst beim Tick des Hauptprogramms, die Erteilung, das Loslassen, das Ende): 300000 Schreibungen 13,8 s (Release) bzw. 14,6 s (Debug), jetzt 0,4-0,8 s bzw.
  1,9 s; die C-VM (mit GIL) brauchte nie lange. Dabei behoben: `drainQueue` löschte `ATTN_SECT` nach dem letzten Blick in die Warteschlange - eine Anfrage
  dazwischen wartete auf eine Erteilung, nach der niemand sah (jetzt wird das Bit danach wieder gesetzt). Ein Spinnen vor dem Schlafen (gemessen: 4000 `pause`)
  machte es auf der belasteten Maschine 5-8mal langsamer - verworfen.
  **Eine Sektion nach der anderen** (seit 23.11.2026, `g_sectHeld`, `sectClaim`): erteilt wird eine Sektion nur, solange keine andere läuft - ob das
  Hauptprogramm sie erteilt (`fire_sectionGrantMain` in `drainQueue`) oder ein Thread sie sich selbst nimmt (`fire_sectionGrantedAway`); die anderen warten
  geparkt in `blockUntil` wie jeder wartende Task, nicht an der Sperre der Globals. `sectionRelease` gibt das Zeichen zurück (`sectFree`) und weckt die älteste
  wartende Anfrage, wenn sie sich ihre Sektion selbst nehmen darf - nur wenn ein Thread wartet (`g_sectWaiters`; die Warteschlange hält auch die erledigten
  Anfragen, die das Hauptprogramm noch nicht herausgenommen hat, beim Schreiben in einer Schleife Tausende). Die Erteilung selbst ist ein Compare-and-Swap
  auf `granted`: das Hauptprogramm und der Thread können dieselbe Anfrage beanspruchen - nahm der Thread sie, lief seine Sektion und gab er das Zeichen
  zurück, zwischen dem Blick des Hauptprogramms auf `granted` und seinem Griff nach dem Zeichen, so blieb das Zeichen für eine beendete Sektion genommen
  (die Prüfung der 300000 Schreibungen hing so etwa jedes zehnte Mal; wer das Zeichen umsonst nahm, gibt es zurück). Vorher nahm jeder Thread, der fragte, während das
  Hauptprogramm bediente, seine Sektion sofort und wartete dann in `domWriterEnter` - an der Bedingungsvariablen der Sperre, mit seinem System-Thread: ein
  Worker des Pools (oder der Thread des Hauptprogramms), der so lange keinen Task ausführt und nicht als blockiert zählt. Gab der Task in der Sektion seinen
  Worker ab (das Ende seiner Zeitscheibe an einem sicheren Punkt in der Sektion - ein Aufruf, eine Schleife -, das Hauptprogramm, das seinen Thread
  zurückwill), warteten alle Worker in `domWriterEnter` auf ihn, und keiner war mehr da, ihn weiterlaufen zu lassen: eine Verklemmung (native/3510, 30
  Threads eines `Http.AppServer`, unter ASan und ohne; gdb: alle Threads in `sectionAcquire`, `g_dom.writer` gesetzt, der Task mit der Sektion in der
  Warteschlange der bereiten). native/3545 (40 Threads, Sektionen mit Aufrufen mit Schleifen) blieb so jedes Mal hängen. Das Schreiben in einer Schleife
  bleibt schnell (300000 Schreibungen: 0,15-0,23 s wie vorher).
  Abweichungen von der VM: Actor-Referenzen und Objekt-Argumente von Nachrichten gelten als Referenzen (ein Actor muss die Threads überleben, die ihn benutzen); `try sync`
  liefert nie `false` (es gibt nur einen Strang zur Zeit); ein `leave`/`terminate` in einem Destruktor/einer Property wirkt nativ erst an deren Ende; nach einem `leave` in
  einem Thread zerstört dieser auch das, was er in `taking`-Kopien angelegt hat (die VM ließ es liegen). Hosts brauchen `-pthread`
(`compileArgs` des Ziels); auf FreeRTOS sind Fire-Threads Tasks (`threadStart`), eine kleine Stackgröße ist die häufigste Fehlerquelle (`FIRE_THREAD_STACK_BYTES`, `stackBytes`).

### Bridges: Time und `Sleep` - umgesetzt

Die Natives einer `#import`-Bibliothek stehen in einem eigenen Header `packages/<name>/native/fire_bridge_<name>.hpp`, den die erzeugte Datei nur einbindet, wenn das Programm
die Bibliothek importiert (`bridges/` liegt neben `fire_rt.h`; `NativeRuntimeFiles` schreibt sie mit). Sie benutzen die Runtime und die Plattformschicht (`plat::`), nie ein
Betriebssystem-Header direkt. **`time`** (`fire_bridge_time.hpp`): `Sleep`, `DateTime.Now/UtcNow`, Kalenderrechnung, `ToString(format)` (die .NET-Zeitformate, Invariant Culture),
`Parse`/`TryParse`, `TimeSpan`-Text. Was der Header von der Plattform braucht: `plat::unixMicros()` (Wanduhr) und für `Sleep` ohne Threads `plat::sleepMs`; die Zeitzone kommt aus
`localtime_r` (mit `FIRE_NO_LOCALTIME` auf Boards ohne Zeitzonen: Ortszeit = UTC).

* `Sleep(zeit)` (`TimeSpan`, `500ms`, Zahl = Millisekunden) schläft **nicht taub**: mit Threads wartet es ohne GIL (`blockUntil`), `terminate` beendet es sofort (danach geht
  das Programm den Weg von `leave`), und das Hauptprogramm bedient dabei die Warteschlange der Threads (Sektionen, `fire global`-Aufträge, ihre Ausnahmen).
  Eine falsche Angabe ist eine `TimeException` mit den Texten der VM.
* Abweichung: `DateTime.Parse` liest eine Teilmenge der .NET-Formate (ISO-Datum und -Zeit mit `Z`/`+hh:mm`, `yyyy-MM`, `M/d/yyyy`, Monatsnamen (auch `March 2024`), `3:45 PM`, `GMT`); sonst `undefined` bzw. `TimeException`.

**`io`** (`fire_bridge_io.h`, C - auch mit TinyCC): Streams (Datei, Speicher, Konsole), Dateien, Verzeichnisse, Pfade, UTF-8 (der Decoder ersetzt ungültige Folgen wie .NET). Die
Handle-Tabelle und die Fehlerbehandlung (`__IOLastError` je Thread: `g_ioError` in den Thread-Variablen) sind in der Brücke, das Dateisystem bringt das Paket selbst mit
(`platformSources` von `io.fireproj`, je Plattform eine Datei in `packages/io/native/`): `fire_fs_open/tell/seek/truncate/fileSize/fileTime/removeFile/copyFile/moveFile/makeDirs/removeDir/list/
fullPath/...` (die Schnittstelle und das Gemeinsame: `fire_fs_c.h`). Mitgeliefert: `fire_fs_posix.h` (POSIX-Aufrufe; für `posix`, `wasm` und - über `fire_fs_board.h` mit `FIRE_FS_ROOT` für relative Pfade und
32-Bit-Positionen - `esp32` und `freertos`: SPIFFS/FAT/LittleFS über das virtuelle Dateisystem von ESP-IDF), `fire_fs_win32.h` (die Wide-API von Windows), `fire_fs_dos.h` und `fire_fs_none.h`
(`default`, und auf einem Board mit `FIRE_NO_FS`: Dateioperationen scheitern mit `NotSupported`, Konsole und `MemoryStream` gehen). Ein neues System ist eine neue Datei im Paket. (`graphics` liest Bilder und
Systemschriften über dieselbe Schicht; eine C++-Schicht für Dateien gibt es nicht mehr.)
Die Richtlinie des Hosts (`IoPolicy`) ist ein Übersetzungsschalter: `FIRE_IO_POLICY(vollerPfad, zugriff, grund, größe)` (eine Funktion `int(const char*, int, char*, size_t)`, 1 erlaubt; vor den
Includes in der Zielkonfiguration), Standard: alles erlaubt.
Abweichungen: Standardeingabe wartet bei `Read` auf die verlangte Byteanzahl oder das Ende; `IO.Stdio` schreibt direkt auf `stdout`/`stderr` (gemeinsame Pufferung mit `print`);
was ein Skript offen lässt, wird am Programmende geschlossen (statisches Destruktor-Netz).

**`devices`** (`fire_bridge_devices.h`, C): Geräteverwaltung (Handles, Kennungen `treiber:port`, Standardgerät), Empfangspuffer mit Paketgrenzen und `WaitFor`/`WaitForString`. Welche Geräte
es gibt, bestimmen **Treiber**: `FIRE_DEVICES` (Komma-Liste in der Reihenfolge der Anmeldung, Standard `"serial"`; `"loopback"` ist ein simuliertes Gerät `loopback:echo`, das nach 5 ms zurücksendet,
was es bekommt) und `FIRE_DEFAULT_DEVICE` (Kennung des Standardgeräts, `Device.Default`) - beides als `defines` im Ziel. Die seriellen Ports bringt das Paket selbst mit
(`platformSources` von `devices.fireproj`, je Plattform eine Datei in `packages/devices/native/`, Schnittstelle in `fire_dev_c.h`): `fire_dev_serialNames()` und `FireDevSerialPort` (115200 Baud 8N1, `fire_dev_serialOpen/Close/Read/Write`, Lesen ohne
Blockieren). Mitgeliefert: `fire_dev_posix.h` (termios; Linux `/dev/ttyS*|ttyUSB*|ttyACM*|ttyAMA*`, macOS `/dev/tty.*|cu.*`), `fire_dev_win32.h` (Win32-Kommunikations-API, Ports aus der Registry),
`fire_dev_esp32.h` (UART-Treiber von ESP-IDF; `FIRE_SERIAL_PORTS`, `FIRE_UART<n>_TX/RX`) und `fire_dev_none.h` (keine Ports). Die Windows- und ESP32-Teile sind noch nicht auf echter Hardware probiert.
**Es gibt keine Hintergrund-Threads**: Empfangenes wird eingesammelt, wenn das Programm fragt (`HasData`, `Read...`, die Warte-Funktionen, `Connect`) - bis dahin hält es der Puffer des Betriebssystems bzw. des
UART-Treibers. Die Gerätliste entsteht beim ersten Zugriff auf eine Geräte-Funktion und bei jedem `Refresh` (in einem VM-Programm ohne Editor ist sie vor dem ersten `Refresh` leer). Die Warte-Funktionen
benutzen `#timeout` (`SetTimeout` setzt `g_defaultTimeoutTicks`), warten mit freigegebenem GIL und enden bei `terminate`.

**`graphics`** (`fire_bridge_graphics.h`, C - auch mit TinyCC; Zeichencode in `fire_gfx.h`, `fire_gfx_ttf.h`, `fire_gfx_text.h`, `fire_gfx_images.h`, `fire_gfx_slicer.h` daneben in `packages/graphics/native/`;
die Funktion `__GRPHName` heißt im Programm `fire_gfx_Name`): `Framebuffer` (RGBA und Palette, Palette, Transparenz), `Renderer` (Text mit der 8x14-Schrift, Alpha-Blending schaltbar), `Brush` (Füllungen: Rechtecke, Kreise, Ellipsen, Dreiecke, Polygone, Flood-Fill) und `Pen` (Punkt, Linie, Pfad, Umrisse; vorgerenderte Spitze), `Blit` zwischen den Farbmodi, Bilder (PNG, BMP, GIF aus Bytes und aus Dateien) und der `Slicer`. Das ist ein Port von `src/fire.Terminal` ohne
Betriebssystem und ohne Ausnahmen - dieselben Pixel kommen heraus (die Tests vergleichen Prüfsummen mit der VM). Dateien liest es über das Dateisystem von `io` (`"uses": [ "io" ]` in `graphics.fireproj`: `fire_fs_*`, begrenzt durch
`FIRE_IO_POLICY` wie bei IO; Systemschriften ebenso). Die Meldung der letzten fehlgeschlagenen Funktion steht in `g_gfxError` (je Thread). Abweichungen: eine unbekannte oder zerstörte Ressourcen-ID beendet das Programm mit einer Meldung (die VM wirft eine .NET-Ausnahme); die verschachtelten Arrays,
die `Slicer.Slice` liefert, gehören dem globalen Scope (die VM liefert freie Arrays, die ein `ToolPath` behält).

**`windows`** (`fire_bridge_windows.h`, C - auch mit TinyCC; `__GRPHWinName` heißt im Programm `fire_win_WinName`): `Window` zeigt einen Framebuffer und liefert Ereignisse, wie in der VM: `Tick` holt die Ereignisse, zeigt den Framebuffer und führt dann die angemeldeten
Callbacks aus (auf dem aufrufenden Thread mit den echten Globals; eine nicht gefangene Ausnahme beendet nur den Callback und wird gemeldet); `EnableEvents`/`NextEvent` liefern sie als Warteschlange.
Das Fenster selbst ist die **Anzeige**, die das Paket `windows` je Plattform mitbringt (`platformSources` von `windows.fireproj`: `fire_display_select.h` für `posix` und `windows`, `fire_display_wasm.h`, `fire_display_dos.h`, sonst `fire_display_none.h`; die Dateien liegen in `packages/windows/native/`; die Schnittstelle, die Ereignisse und das
Systemaussehen: `fire_display_c.h`): `FireDisplayWindow` mit `fire_display_open/close/pump/present/setVSync/...`.

**Die eigene Anzeige.** `fire_display_desktop.h` wählt beim ersten Fenster, mit welchem Fenstersystem es spricht: Wayland (`fire_display_wayland.h`, wenn
`WAYLAND_DISPLAY` gesetzt ist und libwayland-client lädt), sonst X11 (`fire_display_x11.h`), Win32 (`fire_display_win32.h`), Cocoa (`fire_display_cocoa.h`, aus C über die
Objective-C-Runtime), das Canvas der Seite (`fire_display_web.h`), oder ohne Bildschirm (`fire_display_headless.h`, `FIRE_DISPLAY=headless`).
`FIRE_DISPLAY=x11|wayland|win32|cocoa|web|headless` fragt nach einer. Gelinkt wird nur, was das Betriebssystem immer hat: Linux lädt libX11/libwayland-client/libxkbcommon
zur Laufzeit (`-ldl -lpthread`), Windows linkt user32 und gdi32 (imm32, dwmapi, ole32 werden geladen), macOS die Frameworks Cocoa, QuartzCore und GameController; der Browser nichts.
Gemeinsam: `fire_display_keys.h` (die Nummern der Tasten, Modifier, Maustasten, Cursor - die Programme kennen sie als `UI.Keys`/`UI.Cursor`), `fire_display_common.h` (die Warteschlange
eines Fensters, Drops, Kompositionen, die Ereignisse der Tests), `fire_display_joystick.h` (Joysticks: `/dev/input/js*`, XInput, GameController, Gamepad-API), das Systemaussehen aus
`fire_systheme.h`. Dazu Kompositionen einer Eingabemethode (`FIRE_EV_TEXT_EDITING`, `Window.SetTextInputArea`), `FIRE_EV_SCALE`, Maus herein/hinaus, Fokus, und was hinter dem Fenster liegt
(`Window.Backdrop`: transparent, Blur, Acryl, Mica - je nach System). Entwurf und Stand: [Eigene Plattformschicht, Effekte und ein modernerer Stil](UI_PLATFORM.md).
`fire_display_none.h` (kein Bildschirm: `new Window` wirft eine `HandleUnavailableException`; ein Board-Paket liefert seine eigene Anzeige). Am Programmende (`atexit`) halten die Threads der
Fenstermanager an und die Fenster schließen sich. Die VM nutzt dieselbe Anzeige (die C-Bibliothek von graphics und windows), die Tasten- und Maus-Werte sind dieselben. Die Tests laufen ohne
Bildschirm (`FIRE_DISPLAY=headless`) mit `-DFIRE_DISPLAY_SELFTEST`, das beim Öffnen eine feste Folge von Ereignissen einspeist (jede Anzeige speist dieselbe Folge ein und liefert dieselbe
Ausgabe); die UI-Bibliothek (`#import "ui"`, reines fire) läuft damit nativ und zeichnet dieselben Pixel wie in der VM.

Das **Schweben** eines Zugs aus einem anderen Programm meldet die Anzeige als `FIRE_EV_DRAG_HOVER` 42 (mit `x`, `y`) und `FIRE_EV_DRAG_LEAVE` 43, wenn er das Fenster ohne Drop verlässt.
**Bilder und Dateien in der Zwischenablage**: `fire_display_clipboardGetImage/SetImage/HasImage` (PNG- oder BMP-Datei; gesetzt als `image/png` und `image/bmp`, unter Windows `CF_DIB`) und
`fire_display_clipboardGetFiles/SetFiles/HasFiles` (Pfade zeilenweise; `text/uri-list` und `x-special/gnome-copied-files`, unter Windows `CF_HDROP`); `fire_display_none.h` hat für alle Arten
eine Zwischenablage im Programm (`fire_display_memClipboard`). `-DFIRE_DISPLAY_SELFTEST_HOVER` speist ein Schweben mit Verlassen und eines mit Drop ein. Was ein anderes Programm vor dem Start
kopiert hat, ist beim ersten Zugriff auf die Zwischenablage da.

**Ziehen aus dem Fenster** (`Window.StartDrag`): `fire_display_startDrag` der Anzeige gibt das Fenster des Betriebssystems an `fire_dragout.h`: unter Windows OLE (`DoDragDrop`, `IDataObject`
mit `CF_UNICODETEXT`/`CF_HDROP` und `IDropSource` in C, `ole32.dll` zur Laufzeit), unter X11 die Quelle von XDND (libX11 per `dlopen`, die Typen von Xlib selbst beschrieben - kein Header,
keine Link-Bibliothek). Unter Wayland `fire_dragout_wayland`: auf dem `wl_display` der Anzeige eine eigene Warteschlange mit eigener
Registry, `wl_seat` (bis Version 5), `wl_data_device_manager` (Version 3) und einem eigenen `wl_pointer`, der die Seriennummer des Tastendrucks für `start_drag` lernt (`fire_dragout_wlPump` nach jedem
`fire_display_pump`); fürs Ziehen eine `wl_data_source` und ein `wl_data_device`, dann wird die eigene Warteschlange abgearbeitet, bis `dnd_finished` (die letzte
`action`: Kopie/Verschieben) oder `cancelled` kommt - `send` wird in den Deskriptor geschrieben (ohne SIGPIPE). libwayland-client per `dlopen`, die nötigen Signaturen selbst beschrieben (kein Header).
macOS, der Browser und `fire_display_none.h` sagen 0; `fire_display_canStartDrag` (`Window.CanStartDrag`) sagt das vorher (die Anzeigen `win32`, `x11` und `wayland`, diese, sobald die eigene Warteschlange bereit ist), und das `ui` lässt ein Ziehen sonst im Fenster. Zeigt der Thread eines Managers das Fenster, bekommt er den Auftrag (`FireWinShared.dragReq`) und zieht dort; das Programm wartet
ohne die GIL. Die Tests ziehen unter Xvfb mit einer "Hand" aus XTest aus einem Fenster (nativ, `Window.Show`, die VM) in ein natives Programm und unter Wine (OLE, zwei Prozesse) genauso; Wayland
mit weston (X11-Backend unter Xvfb), die Hand findet die Fenster dort an ihrer Farbe.

Ändert der Nutzer die Fenstergröße, liefert `pump` das Ereignis `FIRE_EV_RESIZE` (4, mit `width`/`height`; nur wenn sich die Größe wirklich geändert hat); `Window.AutoResize` (`AutoResizeMode`: 0 `None`, 1 `Trivial`, 2 `Fluent`; `FireWinState.autoResize`) bringt dann den Framebuffer
(`fire_gfx_fbResize`, gleiche Gültigkeitsgrenzen wie in der VM) auf diese Größe. Mit `Fluent` setzt `fire_winb_pumpHere` vor `fire_display_pump` den Hook `fire_display_setLive(display, fn, ctx)` (nur mit `FIRE_DISPLAY_LIVE_RESIZE`, heute
nur `win32`): die Größenschleife des Systems (`WM_ENTERSIZEMOVE`..`WM_EXITSIZEMOVE`, `WM_SIZE`, ein 16-ms-Zeitgeber) ruft ihn, er führt den Rückruf des Typs 90 (`Window.LiveCycle`, derselbe Zyklus wie `Tick`) aus; `liveBusy` in Anzeige, Brücke und
Fire-Seite verhindert Verschachtelung. Andere Anzeigen ignorieren `Fluent` (Ereignisse kommen auch beim Ziehen, oder die Plattform erlaubt es nicht) und verhalten sich wie `Trivial`. `-DFIRE_DISPLAY_SELFTEST_RESIZE` speist stattdessen ein Resize auf 90x70 ein.
Fenstergrenzen (`Window.Resizable`, `MinWidth`, `MinHeight`, `MaxWidth`, `MaxHeight`; GRAPHICS_LAYER.md): `FireWinShared` hält `fixedSize` und `limMinW`..`limMaxH`, `fire_win_WinSetLimits` (Brücke 57, `__GRPHWinSetLimits`) setzt sie, klemmt `width`/`height` vor dem Öffnen (mit `autoResize` auch den Framebuffer) und gibt sie der Anzeige über `fire_display_setLimits(display, resizable, minW, minH, maxW, maxH)` weiter (nur mit `FIRE_DISPLAY_LIMITS`; im Thread der Anzeige: `limReq` wird in `fire_winb_applyRequests` abgearbeitet, `fire_winb_ensureOpen` setzt sie vor `fire_display_open`). `fire_win_WinSetSize` klemmt mit `fire_winb_clamp` (zuerst größte, dann kleinste Größe: die kleinste gewinnt), die Anzeigen noch einmal für sich (`fire_<dx>_clamp`) und für Größenereignisse des Nutzers.
Finger und Joysticks meldet die Anzeige als `FIRE_EV_TOUCH_DOWN/MOVE/UP` (16-18; `finger`, `x`, `y` in Framebuffer-Pixeln, `pressure`) und `FIRE_EV_JOY_AXIS/BUTTON_DOWN/BUTTON_UP/HAT/ADDED/REMOVED` (32-37; `joystick`, `index`, `value`); `fire_display_setTouchMouse`/`fire_display_touchMouse` schalten die Mausereignisse aus Fingern (Window.TouchMouse). `-DFIRE_DISPLAY_SELFTEST_INPUT` speist eine feste Folge solcher Ereignisse ein.

**Zeiger** (`unsafe`, SPEC 8.3): ein Zeiger ist ein `K_Pointer`-Wert auf die Speicherstelle einer Variablen, eines Feldes oder eines Array-/Puffer-Elements (`ref`-Argumente). `&`, `*`, `*p = v`,
Zeiger auf Zeiger, der Vergleich, `p + n`, `p - n` und `p - q` laufen wie in der VM. `width` sagt, wohin er zeigt: 0 eine Variable oder ein Feld (der Versatz in Elementen steckt in `unit`: ein Zeiger darauf ist ein
"Array mit einem Element", benutzbar nur bei Versatz 0), 1 ein Byte eines Puffers, 2 ein Element eines Arrays (beide tragen das Handle des Arrays: `unit` = Platz, `reserved` = Generation). `ptrRead`/`ptrWrite`
prüfen mit `ptrValid` (Versatz, zerstörtes Array, Grenzen: eine fangbare `IndexOutOfBoundsException`/`DestroyedException` wie in der VM); für die Grenzen hält die Handle-Tabelle den Kopf jedes Platzes
(`FIRE_PTRBOUNDS`, nur wenn das Programm die Adresse eines Elements nimmt). Mit `#performance` (`FIRE_UNCHECKED`) wird nichts geprüft.

### Plattformschicht

Alles, was vom Betriebssystem oder Board abhängt, steht **in einem Ordner je Plattform**: `native/platform/<name>/fire_platform.h` (C, für die Runtime) und `fire_platform.hpp` (C++, `fire::plat` für die Natives). Die Runtime (`fire_rt.h`) benutzt
nur diese Schnittstelle (`fire::plat`):

| | |
|---|---|
| `nowMs()` | monotone Uhr in Millisekunden |
| `exitProcess(code)` | Programm beenden (hosted: `exit`/`_Exit`; FreeRTOS: `abort`, es gibt keinen Prozess) |
| `Mutex`, `CondVar` (`wait`, `waitFor(ms)`, `notifyAll`, immer mit gehaltenem Mutex) | Sperren und Warten (GIL, Ereignisse, `process`, Sektionen) |
| `threadStart(fn, arg, stackBytes)`, `threadJoin` | ein Fire-Thread |
| `tlsGet/tlsSet` (nur mit `FIRE_TLS_STRUCT`) | ein Zeiger je Task, wo es kein `thread_local` gibt |

Mitgelieferte Pakete: `std` (gemeinsame Basis der Hosts: `std::thread`, `std::mutex`, `std::condition_variable`), `posix` und `windows` (nehmen `std`; hier kommen später Dateisystem,
Konsole, serielle Ports, Fenster hinzu), `freertos` (Tasks, Semaphoren; `CondVar` aus binären Semaphoren: jeder Wartende reiht seine eigene ein, `notifyAll` gibt alle frei)
und `esp32` (nimmt `freertos`; Stack in Bytes, Kerne). Der Zustand eines Ausführungsstrangs (`g_unwind`, `g_handlers`, Pool, ...) ist eine Liste (`FIRE_THREAD_VARS`):
auf Hosts `thread_local`-Variablen, mit `FIRE_TLS_STRUCT` Mitglieder einer Struktur, die am Task hängt (`vTaskSetThreadLocalStoragePointer`, Slot `FIRE_TLS_INDEX`, es muss
`configNUM_THREAD_LOCAL_STORAGE_POINTERS` größer sein) und über Makros wie `g_unwind` erreichbar sind - Programme ohne Threads zahlen nichts.
Einstellungen des FreeRTOS-Pakets (als `defines` der Zielkonfiguration): `FIRE_THREAD_STACK_BYTES` (Standard 8192), `FIRE_FREERTOS_STACK_BYTES` (der Stack wird in Bytes angegeben, ESP-IDF),
`FIRE_THREAD_PRIORITY`, `FIRE_THREAD_CORE`, `FIRE_TLS_INDEX`.

Eine eigene Plattform ist ein Ordner mit `fire_platform.hpp` (Vorlage: die mitgelieferten); die Zielkonfiguration nennt ihn (`platformPath`). Der **FreeRTOS-Simulator**
(`native/sim`, auf pthreads; `NativeRuntimeFiles.WriteSimulatorTo`) erlaubt, ein FreeRTOS-Programm am PC zu probieren; die Tests lassen dieselben Thread-Programme darauf laufen
(`FreeRTOS == VM`).

### Ein Ziel, ein Compiler, eine Toolchain ergänzen (ROADMAP 13)

Drei Achsen, jede mit einer Datei pro Fall - keine große Datei voller `#ifdef`:

* **Compiler-Dialekt** (`native/runtime/cc/`): `fire_cc.h` wählt **eine** Datei je Compiler-Familie - `fire_cc_gcc.h` (gcc, clang),
  `fire_cc_msvc.h`, `fire_cc_watcom.h` (Open Watcom), `fire_cc_generic.h` (TinyCC und jeder andere C99-Compiler). Sie definiert, was C nicht überall
  gleich sagt: `FIRE_COLD`, `FIRE_LIKELY`, `FIRE_NORETURN`, `FIRE_NOT_REACHED(r)` (nach einem Aufruf, dessen Nicht-Rückkehr der Compiler nicht kennt),
  `FIRE_TLS_KEYWORD`, `FIRE_STATIC_ASSERT_C` (ohne `_Static_assert`: ein Array negativer Größe), `FIRE_CC_RUNTIME_BEGIN/END` (Warnungen um die Runtime),
  `FIRE_FAR`/`FIRE_HUGE` (16-Bit-x86) und, wo die C-Bibliothek oder die FPU anders rechnet, `FIRE_CC_FEQ` (`==` mit NaN: die 8087-Emulation von
  Open Watcom meldet "gleich") und `FIRE_CC_FIXED` (`printf("%.*f")` rundet dort eine Hälfte weg von null), dazu ein `nearbyint`, das zur geraden Zahl rundet.
  `fire_rt.h` enthält keine Abfrage eines Compilers mehr. Ein neuer Compiler: eine Datei hier und eine Zeile in `fire_cc.h`.
* **Toolchain** (`src/fire.Native/Toolchains/`): eine Art von Toolchain mit eigenem Treiber implementiert `IToolchainDriver` (Kommandozeile aus einer
  `CompileRequest`, Suche des Compilers, Umgebung seiner Programme) und steht in `ToolchainDrivers`; ihr Standard (`Default`) wird ein eingebauter Name
  (`"toolchain": "watcom"`). `NativeBuilder.CompilerCommand` fragt zuerst die Treiber - gcc, clang, msvc, tcc und emscripten stehen (noch) dort selbst.
  `WatcomToolchain`: `owcc` übersetzt und bindet in einem Schritt (C99, jede Funktion in einem eigenen Segment - ein Segment des Real Mode fasst 64 KB),
  gefunden auf dem PATH, unter `%WATCOM%`, `Toolchains/watcom` (das alte `Toolchain/watcom`) oder `/opt/watcom` - dort in `binnt64`/`binnt` (Windows) bzw. `binl64`/`binl` (Linux), die
  64-Bit-Compiler zuerst (das portable Archiv, das spark herunterlädt, bringt nur die 32-Bit-Compiler `binnt`/`binl`); es setzt `WATCOM` und `INCLUDE` für seine Programme.
* **Ziel und Plattform**: das Zielprofil (`TargetProfile`; die alten PCs in `TargetProfile.Pc.cs`, eine Familie je Datei) nennt Plattformpaket, Toolchain,
  Breiten und die Schalter des Ziels für den Compiler (`dos16`: `-bdos -mcmodel=h -march=i86 -mstack-size=...`). Das Plattformpaket ist ein Ordner aus kleinen
  Auswahl-Headern je Teil (`fire_platform.h`), die auf gemeinsame Umsetzungen in `std/` zeigen (`fire_platform_dos.h`,
  `fire_env_dos.h`, `fire_*_none.h`); eine neue Umsetzung eines Teils ist eine neue Datei in `std/`, ein neues Ziel ein neuer Ordner. Alle übrigen Teile (Dateisystem, Netz, TLS,
  Geräte, GPIO/I2C/SPI, USB, WLAN, Ton, Anzeige, Konsole, Hardware) bringen die Pakete selbst mit (`platformSources`, ROADMAP 13.3b); ein Paket, das die Schicht eines
  anderen braucht, nennt es in `native.uses` (graphics -> io, tls -> net, circuits -> audio). Die Auswahl je Plattform bleibt wie geschrieben: die Datei der Plattform bindet die Umsetzung ein, die sie wählt (auch in `#if`) - die Dateien, die so eingebunden werden, stehen in `native.headers` und liegen in jedem Build als Dateien unter `pkg/<import>/` neben dem Programm (das `#include` nennt sie dort).

**`dos32`** (DOS mit DOS-Extender ab 386, ROADMAP 13.4): Open Watcom `wcc386` über `owcc -bdos32a` - der Stub ist der ganze Extender DOS/32A, das Programm
ist eine .exe (der Treiber legt `binw` auf den PATH, dort liegen die Stubs). Flacher Speicher, `int`/`float` 64 Bit, `word` 32 Bit, 256 KB Stack, fire-Threads
über den eigenen Scheduler (`std/sched/fire_ctx_x86_32.h`: setjmp/longjmp, ESP für einen neuen Task, IRQ 0 als Takt). Die Plattform ist dieselbe Datei wie bei
dos16 (`std/fire_platform_dos.h`: Uhr, Schlafen, Ende über die C-Bibliothek, die unter DPMI genauso geht). Die Packages: `platform/std/fire_dos_bios.h` macht die
DOS-Dateien von console, windows und devices für beide Ziele gleich; machine `fire_machine_x86_32.h`, dos `fire_dos_dpmi.h`; xms und x86 nicht. Getestet in
DOSBox-X mit den Programmen von dos16 (dieselbe Ausgabe wie die VM mit den Breiten von dos32).

**`win16`** (Windows 3.x, ROADMAP 13.7): Open Watcom über `owcc -bwindows`, Huge Model, gelinkt mit der C-Bibliothek des Large Model für Windows
(`clibl`, `math87l`, `emu87`, `windows`); der Treiber nimmt `h/win` in INCLUDE. Der Einstieg heißt `fire_win16_main` (`EntryPoint.Name`), `WinMain` in
`std/fire_platform_win16.h` ruft ihn. Ausgabe: `FIRE_STDOUT` (eine Datei) oder ein Fenster am Ende. Achtung im Huge Model: `NULL` ist ein `__huge`-Zeiger -
Handles (HWND, ...) mit 0 vergleichen, Zeiger an Windows mit `(LPCSTR)` / `FAR` übergeben. Getestet unter Wine. fire-Threads: Aufgaben des eigenen Schedulers
(`std/sched/fire_ctx_win16.h`): jede Aufgabe hat ein eigenes Stack-Segment (`GlobalAlloc`, Offset 0, die 16 Bytes Stack-Kopf von Windows bei SS:0), darum `-zu`
und keine Stack-Prüfung; Windows und Wine rufen Fensterprozeduren mit DS = SS auf, die von fire laden ihr DGROUP selbst (`__loadds`); ohne Timer-Interrupt
fragt jeder 256. Safepoint `GetTickCount` (Zeitscheibe 55 ms). **wasm**: dieselben Aufgaben auf den Fibers von Emscripten (`fire_ctx_emscripten.h`,
über `FIRE_GREEN_THREADS` in `fire_platform_posix.h`); wartet jede Aufgabe, bekommt die Seite den Thread (`emscripten_sleep`). Der Stack (32 KB) kommt über `option stack=` von wlink in den
NE-Header - `-mstack-size` erreicht ihn bei `-bwindows` nicht (es blieben 8 KB; ein Überlauf endet in einer Messagebox der Stack-Prüfung).

**`bios16`** (ein PC ohne Betriebssystem im Real Mode, ROADMAP 13.5): dieselbe Runtime und dieselben Breiten wie dos16, aber kein DOS darunter. Der Treiber
übersetzt zuerst `platform/bios16/fire_bios16_start.asm` (wasm; `ToolchainDriver.PreCommands`) und bindet mit `option start=_cstart_`, `nodefaultlibs`,
`clibl`/`mathl` (Gleitkomma über Aufrufe, `-fpc`: der Emulator emu87 patcht Code und braucht DOS) und `nofarcalls`; danach schreibt er das Boot-Image
(`ToolchainDriver.AfterLink`: `<programm>.img`, eine FAT12-Diskette von 1,44 MB - `Fat12Image`: der Bootsektor aus `BiosBootSectors`, `FIRE.EXE` als erste
Datei am Stück, die Dateien und Ordner von `disk/` neben dem Programm). Der Bootsektor (`fire_bios16_boot.asm`, nasm, mit BPB; ein Test vergleicht die
eingebauten Bytes mit seiner Ausgabe) findet `FIRE.EXE` im ersten Sektor des Wurzelverzeichnisses, lädt die Exe, reloziert sie und springt hinein. Der Start setzt
DGROUP und den Stack, löscht das BSS, baut eine PSP nach und legt `int 21h` auf `fire_bios_int21` (`fire_bios16_libc.h`): die Dienste, die die C-Bibliothek
von Watcom ruft (Konsole auf Bildschirm und COM1, Tastatur, Uhr aus den Ticks des BIOS, Datum aus der RTC, Vektoren, Ende über den Debug-Port von QEMU).
`malloc` und Co. kommen aus einem eigenen Heap bis zur Grenze aus `int 12h`, die kleinen Blöcke der C-Bibliothek aus 8 KB in DGROUP. Das Ziel **`bios16-dos`**
(`FIRE_BIOS_MINIDOS`) bindet zusätzlich `fire_bios16_dos.h` ein: das Mini-DOS beantwortet die Dateifunktionen lesend aus der FAT12-Diskette (Geometrie und
Laufwerk aus dem BPB, der bei 0000:7C00 bleibt; gelesen über einen Sektorpuffer, der keine 64-KB-Grenze schneidet - der DMA der Diskette kann das nicht) und
den DOS-Speicher aus demselben Heap; schreibende Funktionen enden mit Fehler 5. Die Packages nennen das Ziel in `platformSources` (`bios16-dos`: wie
`dos16`). Eine Diagnose: `-DFIRE_BIOS_TRACE21` meldet die Funktionen von `int 21h`, die niemand beantwortet, auf der Konsole. Getestet in QEMU
(`qemu-system-i386`, Ausgabe über COM1). Achtung: wlink macht aus Far-Calls im selben Segment `push cs; call near`; ein solcher Call, der unter IP 0
umläuft, ist auf einem x86 richtig, QEMU 8.2 (TCG mit verketteten Blöcken) maskiert die IP aber nicht - daher `nofarcalls`.

**`dos16`** (DOS im Real Mode ab 8086, ROADMAP 13.3) - Stand: Programme ohne Imports laufen (Zahlen, Strings, Objekte, Arrays, Ausnahmen, Einheiten), getestet in
DOSBox-X: von den 139 nativen Testprogrammen ohne Imports laufen alle wie in der VM außer `#performance` (weicht gewollt ab); dazu Dateien (`io`/`filesystem`
mit DOS-Pfaden). Huge Model (`-mcmodel=h`): Zeiger 32 Bit und über Segmentgrenzen gerechnet, also mit `int`/`float` von 32 Bit (Standard des Ziels) ein 8-Byte-Wert;
`word` 16 Bit. Die Runtime rechnet die Größe jedes Blocks breit (`blockSize`, nie ein kleinerer Block); die Daten von Arrays und Puffern dürfen über 64 KB groß
sein (`dataAlloc`: `halloc`; Löschen, Kopieren und `fread`/`fwrite` in Stücken bis zum Segmentende: `FIRE_CC_ZERO`, `FIRE_CC_COPY`, `FIRE_CC_IO_STEP`).
Gebunden wird gegen die C-Bibliothek des Large Model (ihr Code passt in das eine Segment `_TEXT`, der des Huge Model nicht; gleiche Aufrufkonvention).
fire-Threads laufen dort als Aufgaben des eigenen Schedulers (`std/fire_sched.h`, ROADMAP 13.2b): gewechselt wird an den Safepoints (der GIL gibt ab, `FIRE_PLAT_YIELD`)
und beim Warten; `INT 1Ch` setzt nur ein Flag (`FIRE_PLAT_PREEMPTED`), im Interrupt wird nie gewechselt. Der Wechsel des Kontexts je Architektur in `std/sched/`.
Die Konsole (`#import "console"`) über das BIOS: `std/fire_console_dos.h`.
Offen: Grafik, die Packages `dos`/`machine`/`xms`, `#intwidth 16`.

### Zielkonfiguration (`fire.native.json`)

Das erzeugte C++ hat oben einen **Zielabschnitt**, den die Konfiguration des Ziels bestimmt: die `defines`, die `includes` (z.B. die FreeRTOS-Header, vor dem Plattformpaket),
`FIRE_PLATFORM_HEADER` (welches Paket) und am Ende der **Einsprung** (`int main()` als Prozess mit dem Exitcode von `terminate(n)`, oder eine Funktion, die der Startcode des Boards
aus einem Task aufruft, z.B. `extern "C" void app_main(void)`). Alles andere liegt im Plattformpaket.

Die Datei (gesucht ab dem Ordner der Quelle nach oben, oder `--config`) enthält, was `build` tut und welche Ziele und Toolchains es gibt:

```json
{
  "engine": "native",            // "vm" (Standard) oder "native": was `build` erzeugt
  "target": "my-board",          // Standardziel; sonst dieser Rechner
  "toolchain": "gcc",            // Standard-Toolchain für Ziele ohne eigene; sonst die erste gefundene
  "stripping": 3,                // was wegfällt: 0 "none" .. 3 "all" (Standard), Zahl oder Name (siehe "Größe des Programms")
  "optimize": "speed",           // die Richtung: "speed" oder "size"; ohne Angabe die des Ziels (siehe "Optimierungsrichtung")
  "globalJobs": "safepoints",    // wann das Hauptprogramm `fire global`-Aufträge abarbeitet: "safepoints" (Standard), "sleep", "sync" (THREADING_DESIGN.md 7)
  "pch": true,                   // der vorkompilierte Kopf der Laufzeit für die Einheiten eines geteilten Baus (Standard; FIRE_PCH=0/1 geht vor - "Vorkompilierte Köpfe")
  "targets": {
    "my-board": {
      "extends": "freertos",     // eingebautes Ziel oder anderes aus dieser Datei; nur Abweichungen stehen hier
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

Felder eines Ziels: `extends`, `platform`, `platformPath`, `includes`, `defines` (`NAME` oder `NAME=WERT`), `entry` (`name`, `kind` = `process`|`function`, `externC`), `compileArgs`, `linkLibs`,
`supportsThreads`, `floatWidth`, `intWidth`, `wordWidth`, `stackBytes`, `symbols`, `imports`, `embedded`, `toolchain`, `optimize`. Eingebaute Ziele: `windows`, `linux`, `macos`, `esp32`, `freertos`.
`wordWidth` (16, 32 oder 64) ist die Breite von `word`, dem vorzeichenlosen Maschinenwort des Ziels (SPEC 8.10a); ohne Angabe die des Ziels, von dem es erbt: 64 Bit auf `windows`,
`linux`, `macos`, 32 auf `esp32`, `freertos`, `wasm`. Das generierte C bekommt `#define FIRE_WORD_BITS N` (`#if word16|word32|word64`, `Word.Bits`); ein Wort ist ein Wert der Art
`K_Word` (die Bits in `v.w`, oberhalb der Breite 0), ein Wortpuffer ein `Buf` mit `elem = sizeof(FireWord)` (`bufWords`, `allocBufOf`). **Schmales C:** wo der Generator ein Wort oder einen Puffer selbst gemacht hat (eine Umwandlung nach `word`, `byte a[n]`/`new byte[n]`, `word a[n]`/
`new word[n]`, ein Element davon), schreibt er Wort-Arithmetik und -Vergleiche, die Speicherung in `byte`/`word` und die Elemente und `length` des Puffers als C aus (`WordV(x + y)`,
`bufOf(b)->data[i]` mit Prüfung von Lebendigkeit und Bereich, sonst der allgemeine Zugriff), dazu `& | # << >>` zweier ints. Eine Prüfsummen-Schleife über einen Bytepuffer
(2 x 200 x 1.000.000 Elemente, `word`-Summe und `byte`-xor, gcc -O2): 4,45 s vorher, 0,41 s nachher. Die Locals bleiben 16-Byte-Werte (gcc hält die Zahlen in Registern);
eigene `uint8_t`/`uintN_t`-Variablen für `byte`/`word`-Locals sind offen (ROADMAP 13, Punkt 2).
**ESP32:** `build -t esp32 -o <projekt>/main` schreibt den Komponenten `main` eines ESP-IDF-Projekts (dazu eine `CMakeLists.txt` mit `include($ENV{IDF_PATH}/tools/cmake/project.cmake)`,
dann `idf.py build`). `app_main` startet das Programm auf einem eigenen Task, weil der Main-Task von ESP-IDF nur 3,5 KB Stack hat: `FIRE_MAIN_STACK_BYTES` (Standard 16384, als `defines`
des Ziels). Geprüft mit ESP-IDF 5.5 im Emulator (`qemu-system-xtensa`, Testfall "ESP32 (ESP-IDF, QEMU)", läuft, wenn `IDF_PATH` gesetzt ist).
**Ein fremdes Ziel ist immer nativ:** `build -t esp32` (oder `wasm`, oder ein anderes System als dieses) baut ohne `--engine` nativ - die VM gibt es nur für den eigenen Rechner
(sie bringt die .NET-Runtime mit), die Ziele des nativen Backends brauchen kein .NET. `--engine vm` mit einem fremden Ziel ist ein Fehler der Befehlszeile.
Toolchains (`kind`): `gcc`, `clang`, `msvc` (Compiler, Standard, Optimierung, Argumente, Bibliotheken, Include-Ordner), `custom` (`command` mit `{cpp}`, `{dir}`, `{out}`, `{args}`, `{libs}`) und
`files` (schreibt nur die Quellen; `layout: "idf-component"` legt dazu eine `CMakeLists.txt` an, `buildCommand` läuft danach im Ordner, z.B. `idf.py build`). Eingebaut: `gcc`, `clang`, `msvc`,
`files`, `esp-idf`. Die Zeilen mit `//` und Kommas am Ende sind erlaubt.

**Größe des Programms.** Ein Programm wird beim Linken gestrippt (gcc/clang: `-s`, macOS `-Wl,-x`): Symbole und Debug-Informationen machen ohne Strippen etwa die Hälfte der Datei aus
(MinGW: 945 KB → 468 KB). `"strip": false` in der Toolchain lässt sie stehen (zum Debuggen); eine Bibliothek für die VM wird nie gestrippt. `"optimization": "size"` wählt das kleine
Profil: gcc/clang `-Os -ffunction-sections -fdata-sections` und beim Linken `--gc-sections` (macOS `-dead_strip`), msvc `/O1 /Gy /Gw` und `/OPT:REF /OPT:ICF` (Beispiel 3D-Szene unter Linux:
464 KB → 404 KB gestrippt → 285 KB mit `size`). Was der Generator gar nicht erst übersetzt, steht im folgenden Abschnitt. Der Editor kennt beides im Dialog „Toolchain Settings“
(Toolchain: Optimization, Strip symbols).

### Optimierungsrichtung (`--optimize speed|size`)

Ein nativer Build hat eine Richtung (`OptimizeFor`): die Befehlszeile (`--optimize`), dann das Projekt (`settings.optimize`), dann `fire.native.json` (`"optimize"`), dann
das Ziel (`TargetProfile.Optimize`, `"optimize"` eines Ziels in der Datei; die PC-Ziele von Open Watcom - `dos16`, `dos32`, `win16`, `bios16` - sind `size`, alle anderen
`speed`). Sie bestimmt die **Flags des C-Compilers** (`NativeBuilder.WithDirection`): `size` ist das kleine Profil (gcc/clang `-Os` mit Sektionen, die der Linker
wegwirft, msvc `/O1 /Gy /Gw` und `/OPT:REF`, Watcom `-Os -oe=0` - kein Inlining: die Ziele erlauben es sonst bis 20 Quads, für den erzeugten Code sind das die schnellen
Wege der Runtime in jeder Funktion; das Beispiel "Scene3D Physics" auf dos16 716 -> 686 KB), `speed` das Flag der Toolchain (`-O2`, `/O2`; ein eigenes wie `-O3` bleibt; Watcom `-Ot`). Ein Debug-Build
bleibt ohne Optimierung. Das Programm trägt sie (`LinkedProgram.Optimize`): bei `size` schreibt der Generator `#define FIRE_OPTIMIZE_SIZE 1`, und die Runtime bettet
dann nichts über die Wahl des Compilers hinaus ein (`FIRE_ALWAYS_INLINE` ist leer; bei `speed` unter gcc/clang `always_inline` - z.B. `leave`, das nach fast jeder
Anweisung läuft). Wo sich ein Umbau des Generators in eine der beiden Richtungen trimmen lässt, fragt er `_program.Optimize`. Gemessen (Dictionary-Benchmark, gcc,
Linux): `speed` 178 KB und 0,49 s, `size` 121 KB und 0,93 s.

### Größe des Programms: was der Generator weglässt

Der Generator übersetzt nur, was vom Programm aus erreichbar ist: Funktionen werden erst beim ersten Aufruf nach Name und Argumentzahl angelegt, Klassen erst beim `new`
(`RegisterClass`), ein Aufruf über den Verteiler (`call_Name_n`) zieht die Methode dieses Namens aller *gemachten* Klassen nach; der C-Compiler wirft nicht erreichte
`static`-Funktionen weg. Die statischen Initialisierer aller Klassen laufen weiter am Anfang (wie in der VM). Was per Name erreichbar ist, hält Code fest:

* **Reflection** (Stufen nach den aufgerufenen `__refl_*`): Mitglieder per Name (`Reflect.Get/Set/Has`, Selektoren, Proben) halten die Felder und Property-Zugriffe der gemachten
  Klassen fest, `Reflect.Call` ihre Instanzmethoden, `Reflect.New` die Konstruktoren aller Klassen der Tabellen. Die Tabellen (`kRfClasses`, `Reflect.Classes()`, `Type.Named`)
  beschreiben die **erreichten** Klassen: gemacht, mit benutztem Code oder statischen Feldern, ihre Basisklassen, `[Keep]`. Vorher erzeugte ein einziger Aufruf von `Reflect.Has`
  (das `ui` tut das für Stile, Trigger und Bindungen) **alle** Klassen des Programms mit allen Konstruktoren und Methoden.
* **JSON**: Schreiben zieht nichts nach; Lesen die Klassen der deklarierten Typen (`Json.Deserialize<T>`, ihre Feldtypen, Unterklassen, Klassen eines Interfaces), ein Slot ohne
  Klasse (`any`, ein Typname als Text) alle; `[NotSerializable]` und `"serializable": false` (das Package `ui`) schließen Klassen aus ([JSON](../stdlib/json.md)).
* **`[Keep]`** (SPEC 5.12) vor einer Klasse behält sie mit allen Mitgliedern, vor einem Mitglied dieses und seine Klasse; nicht vererbt.
* Tabellen: Feldhelfer und Verteiler nur für die Namen, die erreicht werden; gleiche Zweige eines `switch` über die Klassen stehen einmal (`case 3: case 9: ...`); `fp_` (die Adresse
  eines Felds) nur für Namen, deren Adresse das Programm nimmt; die Reflection-Tabellen halten nur die eigenen Mitglieder jeder Klasse (die geerbten kommen zur Laufzeit aus der
  Basisklasse) und jede Namensliste einmal; die Proben-Tabellen ebenso.

**Stufen des Weglassens** (`"stripping"` in `fire.native.json` oder in den Einstellungen des Projekts, `--stripping` auf der Befehlszeile von `build`, `native` und `test`;
eine Zahl oder ein Name; die Befehlszeile geht vor das Projekt, das Projekt vor `fire.native.json`). Jede Stufe lässt weg, was die vorige behält, und mehr:

| `"stripping"` | was bleibt |
|---|---|
| `0` `"none"` | alles: jede Klasse mit allen Konstruktoren, Methoden (auch statischen) und Feldern - wie die VM. `--keep-all` sagt dasselbe. |
| `1` `"protected"` | jede Klasse und jeder öffentliche Member (Methoden, auch statische, Properties, Konstruktoren); ein privater oder geschützter Member nur, wenn das Programm ihn erreicht (ein geschützter, den eine Unterklasse benutzt, ist erreicht). Das ist die Regel einer vorgebauten Library (ihre Schnittstelle und was sie erreicht). |
| `2` `"methods"` | jede Klasse mit ihren Konstruktoren (`Reflect.New` macht jede), Feldern und Properties (Getter und Setter: Proben, `Reflect.Get/Set/Has` und JSON arbeiten an allem); eine Methode nur, wenn das Programm sie benutzt - die Reflection-Tabellen beschreiben sie dann auch nicht. |
| `3` `"all"` (Standard) | was das Programm erreicht: auch eine Klasse, die es nie macht oder benutzt, fehlt (das frühere `"reached"`). |

In jeder Stufe bleiben die Klassen und Member mit `[Keep]` und die **Namen, die das Programm als Literal an die Reflection gibt**: ruft eine Funktion eine Methode von
`Reflect`, `Type`, `Member`, `Selector` oder `Attribute` (`Reflect.New("Dog", [])`, `Type.Named("Dog")`, `Reflect.Call(o, "Bark", [])`, `Reflect.Get(o, "f")`,
`t.Find("Bark")`), behält der Generator jeden Text, den sie als Wert lädt und der eine Klasse nennt (wie `[Keep]`: mit allen Membern), oder der ein Name ist (die Member
dieses Namens der Klassen, deren Objekte es gibt: ihre Methoden mit Verteilern, ihre Felder und Properties). Auch `var n = "Bark"` vor dem Aufruf zählt; ein Text, der
erst zur Laufzeit entsteht, ein `"$type"` von JSON und ein Name aus einer Datei nicht. Die Erkennung ist bewusst grob (jeder Text der Funktion, nicht nur die Argumente
des Aufrufs): sie behält höchstens etwas mehr.

Wird zur Laufzeit etwas gesucht, das weggelassen ist, ist das ein klarer Fehler (`ReflectionException`) statt einer unbekannten Klasse:

* eine Klasse per Name (`Reflect.New`, `Type.Named`, `Type.Of(text)`; nur in Stufe 3): `Class 'Ghost' was left out of the build (stripping 3). Add [Keep] to 'Ghost' or use stripping <= 2.`
  (die Namen der weggelassenen Klassen stehen dafür in `kRfStrippedClasses`);
* ein Member per Name (`Reflect.Call`, auch ein Feld oder eine Property ohne Helfer): `Member 'Dog.Wag' was left out of the build (stripping 2). Add [Keep] to 'Dog.Wag' or use
  stripping <= 1.` - für einen privaten oder geschützten `... or use stripping 0.` (die Zeile `RfClass` einer Klasse nennt dafür ihre weggelassenen Methoden in `stripped`,
  mit der Stufe, die sie behält, vorne: `"1Wag"`).

`Type.Names()` listet die Klassen, die da sind, `Type.Of(o).Methods()` die Methoden, die da sind; `Reflect.Has(o, name)` ist für eine weggelassene Methode `false`.
Die VM behält alles - der Fehler kommt nur in einem nativen Build vor, dieselbe Meldung gibt es in der VM nicht.
`"trim"` (der frühere Schalter) bleibt als Alias: `"all"` ist 0, `"reflection"` (jede Klasse, sobald eine per Name gesucht wird) ist 1, `"reached"` ist 3; steht beides da,
gilt `"stripping"`; `native/4934` (ein Debug-Build strippt), `native/4935` (`-m debug --keep-all` behält alles).

**Bibliotheken.** Mit `linkage` `"source"` ist das Programm ein Ganzes: die Packages und der Prelude werden mit der Stufe des Programms gestrippt. Mit `"static"`
werden die Bibliotheken (`core`, jedes Package, jede Library des Projekts) **für das Programm** gebaut (seit 12/2026): in Stufe 2 und 3 behält jede Bibliothek
nur, was das ganze Programm auf seiner Stufe erreicht (`FgDemand`: einmal das Programm als ein Ganzes erzeugt, ohne es zu übersetzen - seine Funktionen und
Klassen; die Bibliothek bedient nur die Klassen, die es gibt, und erzeugt nur die erreichten Member, ihre Tabellen nennen die weggelassenen für den klaren
Fehler der Reflection). Fehlt einer Bibliothek etwas, das das Programm oder eine andere Bibliothek doch braucht (ein Aufruf eines exportierten Members, eine
Klasse), wird sie in der nächsten Runde damit gebaut (`fgDemandCheck`, staticlinkage.c). Der **Schlüssel** im Cache nennt die Stufe, die Klassen und die
Member, die sie behält: dasselbe Programm nimmt seine Bibliotheken beim nächsten Bau aus dem Cache, ein Programm, das anderes erreicht, bekommt eigene; in
Stufe 1 sind sie wie bisher für alle Programme dieselben (ihre Schnittstelle), in Stufe 0 alles. Mit `"shared"` und `"plugin"` behält eine Bibliothek in jeder
Stufe außer 0 ihre ganze Schnittstelle (Stufe 1): eine Shared Library liegt neben mehreren Programmen und wird von Plugins benutzt, die erst zur Laufzeit
kommen - was sie brauchen, weiß beim Bau keiner; ein Member einer Library per Name ist dort auch in Stufe 2 und 3 da. Gemessen an `tools/ember`
(Release, `static`, ein leerer Cache, gcc 13, `FIRE_BUILD_JOBS=1`): die C-Dateien der zwölf Bibliotheken 11,2 MB -> 5,1 MB, ihr Bau 205 s -> 110 s
(`core` 26,4 -> 14,6 s, `http` 37,8 -> 16,0 s), das Programm 28 s wie vorher, die Datei 10,8 -> 8,8 MB; dafür kostet das Erzeugen eine Runde mehr (das Ganze).
Getestet in `tests/linkage/strip` (static wie source, ein anderes Programm baut eigene, derselbe Bau aus dem Cache, shared behält die Schnittstelle) und
`tests/linkage/cli` (mit `--stripping 1` teilen zwei Programme die Bibliotheken).

**VM und nativ.** Die VM hat jede Klasse des gelinkten Programms; ob das Programm eine Klasse erreicht, weiß sie nicht (dafür bräuchte sie dieselbe Analyse, die der Generator
nebenbei beim Übersetzen macht - und die hängt an seinem Verteiler nach Namen; ein Weglassen in der VM ist Abschnitt 11.6 der Roadmap, offen). Im Standard unterscheiden sich
deshalb genau die Suchen mit einem Namen, der erst zur Laufzeit entsteht, nach etwas, das das Programm sonst nie erreicht (und JSON-`"$type"` außerhalb der deklarierten
Typen); alles, was an einem vorhandenen Objekt arbeitet, ist gleich. `[Keep]` oder eine kleinere Stufe machen die Ausgabe wieder gleich.
**Ein Debug-Build strippt wie ein Release-Build** (seit 12/2026; vorher hatte er immer Stufe 0): Standard Stufe 3, `--stripping`, `"stripping"` und
`--keep-all` wie sonst - `--keep-all` bzw. `"stripping": "none"` ist der alte volle Build. Weggelassen wird nur, was das Programm nie erreicht: es läuft nie, ein
Haltepunkt darin hält nie, ein Schritt kommt nie hinein. Reflection, `UI.M.Member` und die Bindungen von FXML arbeiten wie im Release-Build (Literale, `[Keep]`).
Braucht eine Auswertung des Debuggers etwas Weggelassenes, sagt sie es: `Phantom.y is not in the program (stripped) - build with --keep-all` (`evaluate`,
die Bedingung eines Haltepunkts; die Namen der weggelassenen Klassen und statischen Felder stehen dafür in `kDbgStripped`, `DbgProgram.stripped`). Gemessen an
`tools/ember` (gcc 13, `FIRE_BUILD_TIMES=1`, `FIRE_PROGRAM_CACHE=0`, `FIRE_BUILD_JOBS=1`, ohne ccache, ein geteilter Rechner):

| `tools/ember` | C des Programms | Einheiten | gcc (CPU) | Programm |
|---|---:|---:|---:|---:|
| Debug vorher (Stufe 0) | 16,6 MB | 22 (+ 7 Natives) | 75,6 s | 28,1 MB |
| Debug nachher (Stufe 3) | 9,4 MB | 12 (+ 7) | 47,6 s | 16,5 MB |
| Release (Stufe 3, unverändert) | 8,0 MB | 10 (+ 7) | 145-157 s | 6,8 MB |

Getestet in `fire.Testing` ("Weglassen (stripping): ..." in allen vier Stufen gegen die VM - Literale, Laufzeitnamen, privat, `[Keep]`, Proben in 2 und 3, JSON, die
Aliase; `[Keep]` und JSON als Fälle "Native == VM"; mit `static` in `FIRE_TESTS_ONLY=linkage`).

**Die Stufen am minimalen `ui`-Programm** (Framebuffer, Window, `UI.Root`, ein `UI.Label`, `Run()`; gcc 13 `-std=c11 -O2 -c`, ohne ccache, 4 vCPUs):

| Stufe | C | Zeilen | `gcc -O2 -c` | Objektdatei (davon Code, `size`) |
|---|---:|---:|---:|---:|
| 0 `none` (wie `--keep-all`) | 8,75 MB | 240.700 | 149 s | 6,49 MB (3,46 MB) |
| 1 `protected` | 8,75 MB | 240.700 | 155 s | 6,49 MB (3,46 MB) |
| 2 `methods` | 7,31 MB | 199.700 | 149 s | 6,41 MB (3,46 MB) |
| 3 `all` (Standard) | 2,76 MB | 72.800 | 56 s | 2,74 MB (1,44 MB) |

Die Stufen 1 und 2 sind hier so groß wie 0 (Stufe 1 ergibt dieselbe Objektdatei): `ui` hat kaum privaten Code, den kein öffentlicher Member erreicht, und die
Konstruktoren der rund 140 Klassen des Packages ziehen fast ihren ganzen Code nach (Stufe 2 spart nur die Methoden, die keiner aufruft - gcc hatte die als nicht benutzte
`static`-Funktionen ohnehin verworfen). Für ein `ui`-Programm lohnen nur 3 und, zum Vergleich mit der VM, 0; 1 und 2 sind für kleine Programme ohne große Packages
gedacht, die Klassen per Name machen (der Testfall "Weglassen (stripping)": 990 KB / 990 KB / 495 KB / 303 KB C in den Stufen 0-3). Vor den Stufen (Stand 64b4ccc)
hatte Stufe 3 2,77 MB und `--keep-all` 8,75 MB.

**Messung** (gcc 13 `-std=c11 -O2 -c`, ohne ccache, derselbe Rechner, vorher = Stand vor Abschnitt 11):

| Programm | C vorher | C nachher | gcc -O2 vorher | gcc -O2 nachher |
|---|---|---|---|---|
| minimales `ui` (Framebuffer, Window, `UI.Root`, ein `UI.Label`, `Run()`) | 7,85 MB (220.000 Zeilen, 1430 Funktionen) | 2,29 MB (65.800 Zeilen, 363 Funktionen) | 140 s | 49 s |
| `graphics` + `windows` (Renderer, Rechteck, Linie, Text) | 417 KB | 412 KB | 5,2 s | 5,3 s |
| `scene3d` (der Testfall "Scene3D") | 1,27 MB | 1,23 MB | 17,3 s | 17,5 s |
| JSON (zwei Klassen, `Serialize` und `Deserialize<T>`) | 161 KB | 71 KB | 5,5 s | 3,8 s |
| Reflection (`Type.Of`, `Get/Set/Call/Has`) | 680 KB | 348 KB | 15,5 s | 9,2 s |

`graphics` und `scene3d` benutzen keine Reflection: dort war schon vorher nur das Erreichte übersetzt, der Rest ist echter Code und die C-Bridges. Mit Stufe 0 ist das
`ui`-Programm 8,1 MB groß (alles, auch was vorher ohne Reflection-Zugriff wegfiel).

Was im minimalen `ui`-Programm bleibt, ist im Wesentlichen echter Code: `UI.Root` bringt Ereignisse, Fokus, Popups, Ziehen und Ablegen mit (die Funktionen machen etwa die Hälfte
aus, die Feldhelfer ein Fünftel, die C-Bridges von `graphics` und `windows` ein Achtel). Ein Filter für den Verteiler nach Rapid Type Analysis (eine Methode nur, wenn eine Aufrufstelle
mit passendem statischen Typ sie erreichen kann) bringt hier wenig: 81 % der Aufrufstellen über den Verteiler kennen die Klasse des Empfängers schon, und die Methoden, die ein solcher
Filter höchstens weglassen könnte, sind 4 % des Funktionscodes (die meisten davon gehören Unterklassen von `UI.Element` und blieben) - er ist nicht eingebaut. Ebenso nicht die Natives der Bridges in `#if`-Abschnitten: gcc verwirft ihre nicht benutzten
`static`-Funktionen vor dem Optimieren (Gewinn nur bei TinyCC und an der Größe der Datei).

### Bauen: `build` zeigt auf nativ

`forge build skript.fire [-o ziel] [--engine vm|native] [-t ziel] [--toolchain name] [--config datei] [--keep] [--stripping 0-3] [--keep-all]`: ohne `--engine` gilt das `engine` der Konfiguration (Standard `vm`: die
eigenständige Datei mit der VM, wie bisher). Mit `native` wird für das Ziel übersetzt (`NativeBuilder`: C++ erzeugen, Runtime und Plattformpaket daneben legen) und mit der Toolchain gebaut;
bei `files` ist `-o` ein Ordner. `forge native ...` erzeugt weiter nur das C++ (samt Runtime und Plattformpaket des Ziels). Der Editor hat denselben Weg:
**Tools > Toolchain Settings...** (Seiten links: *Build* mit der Standard-Engine, *Target* mit Plattform/Includes/Defines/Einsprung, *Toolchain* mit Compiler und Argumenten; speichert `fire.native.json` neben dem Skript bzw. Projekt; auch erreichbar über *Project Properties > Native & Toolchain*), **Run > Build** (immer nativ),
und **Build** folgt dem `engine` der Konfiguration.

### Win32-Ressourcen (Build-Aktion `win32Resource`)

Ein Projekt markiert `.rc`- und `.res`-Dateien mit der Build-Aktion `win32Resource` (spark: *Win32-Resource*; `docs/tools/projects.md` "Win32 resources").
Ein nativer Bau für ein Windows-Ziel (`target->platform == "windows"`) übersetzt jede `.rc` mit dem Ressourcen-Compiler der Toolchain und gibt das Ergebnis dem
Binden mit (`build/builder.c`: `nbResourcesFor`, `nbRunResources`, `nbLinkArgsWithResources`; linkage `source` in `nbBuild`, `static`/`shared` in
`nbBuildStatic`):

* **msvc**: `rc /nologo /I "<Ordner der .rc>" /FO "<build>/fire_res<n>_<name>.res" "<datei.rc>"`; die `.res` (auch eine fertige, in den Bauordner kopiert)
  hinter `/link` des Bindens - link.exe nimmt sie, wie sie ist. Eine Antwortdatei (`@datei`, NATIVE_SPLIT 8) nimmt die lange Zeile wie sonst.
* **gcc** (MinGW): `windres` neben dem C-Compiler mit dessen Präfix (`x86_64-w64-mingw32-windres`), `--input-format=rc|res --output-format=coff` zu
  `fire_res<n>_<name>.res.o`, das als Objekt mitgebunden wird.
* **clang**: `llvm-rc` neben clang (`/I`, `/FO` zu einer `.res`, die lld-link nimmt), sonst `windres` wie bei gcc.
* tcc, Open Watcom, `custom` und jedes andere Ziel: eine Zeile im Log, kein Fehler. Ein fehlender Ressourcen-Compiler ist ein Fehler des Baus (ein Trockenlauf,
  `forge buildplan`, plant mit dem Namen des Werkzeugs).

Die Ressourcen werden nacheinander vor dem Binden übersetzt (`rc`/`windres` brauchen Millisekunden) - bei linkage `source` vor dem Schlüssel des
Programm-Caches, der so ihre Ausgaben im Bauordner mit hasht; der Objekt-Cache der Einheiten sieht sie nicht (`.res` und `.o` zählen in `nbObjectSource` nicht
zu dem, was die Einheiten einbinden).

**Symbol und Versionsinfo der Einstellungen als erzeugte `.rc`.** Für jedes Programm für Windows (ein Projekt oder eine Datei: `icon`, `version`,
`fileVersion`, `name`, `codename`, `description`, `author`, `comments` bzw. `#icon`, `#version`, ...) schreibt `nbResourcesFor` mit `nbPeProjectRc`
(`build/peres.c`) `fire_project.rc` in den Bauordner und übersetzt sie mit demselben Ressourcen-Compiler, als letzte der Ressourcen (`fire_project.res` bzw.
`fire_project.o`) - so bekommt auch ein unter Linux mit MinGW oder clang gebautes Programm Symbol und Versionsinfo. Die Werte sind die von
`nbPeVersionInfoOf` (dieselben, die `UpdateResource` schrieb): `1 VERSIONINFO` mit FILEVERSION/PRODUCTVERSION (je 0-65535), FILEOS 4, FILETYPE 1, FILESUBTYPE das
Subsystem, ein `StringFileInfo` `040904B0` (CompanyName, FileDescription, FileVersion, InternalName, LegalCopyright, OriginalFilename, ProductName,
ProductVersion, Comments nur wenn gesetzt) und `Translation 0x409, 1200`; `#pragma code_page(65001)` und `LANGUAGE 0, 0` (neutral wie zuvor); in Zeichenketten
werden `\` und `"` maskiert (`\\`, `""`), Steuerzeichen werden Leerzeichen. Das Symbol steht nicht in der `.rc`: `nbPeProjectRc` schreibt die Bilder der `.ico` als `RT_ICON` (IDs ab 32001) und die Gruppe 1 als `RT_GROUP_ICON` (ihr
Verzeichnis nennt die IDs ab 32001) selbst in `fire_project_icons.res` (`nbResEntry`: ein leerer erster Eintrag, dann je Ressource ein Kopf von 32 Bytes und
die Daten, auf 4 Bytes aufgefüllt). Ein `ICON`-Befehl ginge nicht, weil jeder Ressourcen-Compiler die Bilder einer `.rc` ab 1 zählt und das eigene `.rc` (die
Symbole der Dateitypen) dieselben IDs hätte; rohe Ressourcen in der `.rc` (`32001 3 "datei.bin"`) nimmt rc.exe nicht (RC2169 "not in 2.03 format", nur windres
nimmt sie). link.exe und lld binden die `.res` wie sie ist (hinter `/link` bzw. unter den Eingaben), windres macht COFF daraus (`--input-format=res`,
`fire_project_icons.o`). Die Dateien liegen im
Bauordner und sind mit relativen Namen genannt (keine Pfade zu maskieren); der Programm-Cache hasht sie (die erzeugte `.rc` gehört zum Schlüssel), der
Objekt-Cache nicht (`fire_project*` in `nbObjectSource`).

**Was die eigenen Ressourcen sagen, gewinnt** (wie in cf1757af vereinbart): `nbPeOwnResources` liest sie vor dem Übersetzen - eine `.res` ihre Kopfzeilen
(Typ 16 `RT_VERSION`, Typ 14 Name 1), eine `.rc` leicht, ohne Präprozessor: das Wort `VERSIONINFO` und ein `ICON`-Befehl (ID am Zeilenanfang, dann `ICON`),
dessen ID 1 ist - die Zahl oder ein Name, den ein `#define` der `.rc` oder einer mit Anführungszeichen eingebundenen Datei (`resource.h` neben ihr) zu 1
macht; Kommentare und Zeichenketten zählen nicht, eine `.rc` in UTF-16 (mit BOM) wird auch gelesen. Haben sie Versionsinfo, schreibt die erzeugte `.rc` keine;
haben sie eine Gruppe 1, kein Symbol (je eine Zeile im Log). Nur wo kein Ressourcen-Compiler gefunden wird (tcc, Open Watcom, MinGW ohne windres, msvc ohne
rc.exe - msvc sucht `rc` unter Windows auf dem PATH, anderswo nur neben `cl`, denn ein `rc` auf dem PATH von Linux ist ein anderes Programm) schreibt `nbApplyPeMetadata` (`build/peres.c`, nur unter Windows, Zeile im Log: "No resource compiler ...") nach dem Binden wie bisher - mit eigenen
Ressourcen ohne etwas davon zu ersetzen (`RT_VERSION` nur, wenn sie keine haben; das Symbol als Gruppe 1 hinter dem höchsten `RT_ICON`, außer sie haben
selbst eine Gruppe 1). Ein Trockenlauf plant die erzeugte `.rc` nur mit einem gefundenen Ressourcen-Compiler (oder mit dem Namen, den die eigenen Ressourcen
ohnehin brauchen). Geprüft: `tests/linkage/win32-resources` (die Pläne für msvc, MinGW und clang mit `fire_project.rc`, Bauten mit MinGW: Gruppe 1, die
Zeichenketten der Versionsinfo, das Projekt mit eigener `VERSIONINFO` und `ICON 1`); **auf Windows von Hand**: ein Bau mit msvc (rc.exe), das Symbol des
Programms und der Dateitypen von spark.exe im Explorer, die Versionsinfo in den Eigenschaften der Datei.

**Die Symbole der Dateitypen** (`fileTypes` des Projekts, `docs/tools/projects.md` "File types") kommen in dieselbe `fire_project_icons.res`: `nbTypeIconsFor`
(`build/desktop.c`) nimmt von jedem Typ mit einem Symbol für Windows (`PjFileType.winIcon`: aus `icon` - einer Datei oder einer Liste - die erste `.ico`, sonst
die erste `.png`) die ID seiner Gruppe (`pjFileTypeIconId`: `iconId`, sonst 101 + sein Index); `nbPeProjectRc` schreibt je Typ die Bilder als `RT_ICON`
hinter denen des Programmsymbols (32001 + n ...) und die Gruppe mit der ID des Typs (104, ...) in die `.res`. Eine `.png` wird als einziges Bild
einer Gruppe eingepackt (`nbPeTypeIconImages`: eine ICO darf PNG-Bilder halten; 256 Pixel und mehr stehen im Verzeichnis als 0). Eine ID, der die eigenen
Ressourcen ein `ICON` geben (`nbPeOwnResources` sammelt jetzt alle numerischen IDs ihrer Gruppen, auch über `#define`-Namen und aus einer `.res`), behält
deren Symbol - der Typ wird ausgelassen, mit einer Zeile im Log. Ohne Ressourcen-Compiler schreibt `nbApplyPeMetadata` sie nicht (nur Symbol und
Versionsinfo). spark: die Typen in `tools/spark/app/spark.fireproj` mit den IDs 103-111 des C#-spark, `Assets/filetypes/fileicons.rc` nur noch 101 und 102.

**Die Dateitypen im Programm.** Jedes Programm eines Projekts mit `fileTypes` (keine Bibliothek) bekommt die Liste als Ressource `fire:fileTypes`
(`pjFileTypesData`, `project/projectmodel.c`; `pjLink` in `project/linkplan.c` hängt sie hinter die Ressourcen der Quellen) - in der VM, einer gepackten Datei
und einem nativen Bau gleich, weil alle drei die Ressourcen-Tabelle des übersetzten Programms tragen. Gelesen wird sie mit `Setup.FileType.Declared()`
(`packages/setup`: sucht über `__ResourceCall(0, 0)`, die Zahl der Ressourcen, die mit dem Namen `fire:fileTypes`). Text: `fire fileTypes 1`, dann je Typ eine
Zeile mit tabulatorgetrennten Feldern `name=wert` (id, extensions, mimeType, name, progId, iconId, group, subClassOf, openWithOnly; `\\ \t \n \r` maskiert).
Keine Änderung an Sprache, Laufzeit oder Bytecode. Geprüft: `tests/linkage/filetypes-win32` (die Gruppen 104/102 mit ihren Bildern, eine eingepackte PNG,
die eigene Gruppe 110 gewinnt, die Daten in einem MinGW-Bau, in einem Linux-Bau und in der VM); spark: `forge test tools/spark/app/spark.fireproj`
(FileTypesTable liest die Typen aus der Deklaration).

### Desktop-Eintrag und Dateitypen (Linux)

Ein Programm mit Fenster (`"subsystem": "gui"`) eines Projekts, gebaut für ein Linux-Ziel, bekommt neben sich, was ein Linux-Desktop zum Zeigen und Starten
braucht (`build/desktop.c`, nach dem Binden, auch aus dem Programm-Cache; `docs/tools/projects.md` "Desktop entry and file types (Linux)"): `<name>.desktop`,
das Symbol als PNG (`<name>.png` und `icons/hicolor/<b>x<h>/apps/<name>.png`; aus einer `.ico` jedes Bild - PNG-Bilder wie sie sind, BMP-Bilder mit 1-32 Bit
dekodiert und mit dem Deflater von `packages/compression` als PNG geschrieben), die Symbole der Dateitypen (`icons/hicolor/<b>x<h>/mimetypes/<typ>.png`) und
`<name>-mime.xml` (shared-mime-info) aus der Projekteinstellung `fileTypes`. Exec, TryExec und Icon nennen absolute Pfade des Bauorts (ein Desktop-Eintrag kennt
keine relativen); wer das Programm anderswohin installiert, schreibt sie neu - spark tut das für seine Dateitypen. StartupWMClass ist `<name>`: Fensterklasse
(X11 `WM_CLASS`) und `app_id` (Wayland) der Fenster von fire sind seitdem der Dateiname des Programms (`fire_display_appId`, `packages/windows/native/
fire_display_common.h`; vorher fest "fire"). `"desktopEntry": false` schaltet es ab; Konsolenprogramme, andere Ziele und einzelne Dateien bekommen nichts.
Geprüft: `tests/linkage/desktop-entry`.

### Ausführen und Debuggen aus spark (ROADMAP 8.7)

Neben der Modus-Box steht die **Engine-Box** (*VM* / *Native*, auch **Run > Engine: VM / Native**). Die Wahl gilt für das Projekt des aktiven Dokuments
(`settings.engine`, gespeichert in der `.fireproj`) bzw. für einzelne Skripte (spark-Einstellungen); ohne Wahl gilt das `engine` von `fire.native.json`, sonst die VM.
Mit *Native* bauen F5, F10, F11 und *Run to End* das Programm für das gewählte Ziel (es muss auf diesem Rechner laufen: Plattform `posix` bzw. `windows`, eine
Toolchain, die ein Programm macht) in den Ordner `bin/<ziel>-<modus>` des Projekts (ein Skript: neben sich, ungespeichert: im Temp-Ordner) und starten es:

* **Debug**: gebaut mit `-O0 -g` (MSVC `/Od /Zi`), Symbole bleiben (`NativeLaunch.DebugToolchain`). spark lauscht auf `127.0.0.1` an einem freien Port, startet das
  Programm mit `FIRE_DEBUG=tcp:127.0.0.1:PORT;token=T`, nimmt **eine** Verbindung an, deren `hello` das Token trägt, und wartet, bis der Hauptthread am Eintritt steht
  (`NativeLaunch.LaunchDebug`, `NativeDebugListener`). Danach ist es eine gewöhnliche Debug-Sitzung über `NativeDebugTarget` (`src/fire.Compiler/Debugging`,
  Protokoll: [Debug-Protokoll nativer Programme](NATIVE_DEBUG_PROTOCOL.md)): Haltepunkte, Schritte, Pause, Threads, Scope-Ansicht mit *Set Value...*, unbehandelte Ausnahmen mit *Ignore Error and
  Continue*. Das Stack-Panel (der Operandenstapel der VM) ist ausgeblendet. Passen die Hashes der Quellen im `hello` nicht zu den Texten des Editors, steht eine Warnung
  im Output-Panel. *Stop* schickt `terminate` und beendet den Prozess.
* **Release/Performance**: nicht debugbar (Entscheidung 8.4) - das Programm läuft einfach; stdout und stderr kommen zeilenweise ins Output-Panel, das Ende mit
  Exitcode in die Statusleiste. *Stop* beendet den Prozess.

Auf dem Desktop läuft die Ausgabe des Programms über seinen Prozess, nicht über die Debug-Verbindung (ein ESP32: siehe unten). Getestet ohne die Runtime gegen einen Schein-Agenten in C#
(`FIRE_TESTS_ONLY=debugger`, Block "Natives Debug-Ziel"), dazu Start eines Prozesses mit `FIRE_DEBUG` (ein Programm in bash, das das Protokoll spricht) und - sobald die
Runtime den Debug-Agenten hat - Ende-zu-Ende mit einem echten Debug-Build gegen die VM (Haltepunkt in einer Methode, Tiefe, Locals, `this`, `set`, Step Over bis
zur unbehandelten Ausnahme mit Meldung und Ort, `resume`, die Ausgabe des Prozesses); ohne Agenten in der Runtime wird dieser Teil übersprungen.

#### Fortschritt und Abbrechen (das Build-Fenster von spark)

Jeder Bau, den spark startet (F5 mit der VM, wenn übersetzt wird; Build Native; natives Run/Debug; ESP32 mit `idf.py build flash`; Build; Pack/Install Library), ist ein
**Bau-Auftrag**: dauert er länger als 0,5 s, erscheint ein Fenster mit der Phase, einem Fortschrittsbalken und dem Log (die Befehle der Compiler und ihre Ausgabe, während
sie laufen), dazu **Hide** (Escape; die Statusleiste zeigt den Fortschritt, ein Klick holt das Fenster zurück) und **Cancel** (Ctrl+Break, Ctrl+Pause, Shift+F5,
*Run > Cancel Build*). Erfolg schließt das Fenster (das Log bleibt im Build-Log), ein Fehler lässt es mit der Meldung offen, Abbrechen schreibt *Build cancelled* ins
Output-Panel.

Die Schnittstelle dafür ist **`BuildMonitor`** (`src/fire.Native/BuildMonitor.cs`), kein Auswerten von Text:

* `NativeBuilder.Build(..., monitor)`, `NativeBuilder.BuildSafe(..., monitor)` und `ProjectBuilder.PackLibrary(plan, ordner, monitor)` nehmen einen Monitor
  (`new BuildMonitor(token, progress, log)`); innen ist er `BuildMonitor.Current` (ein `AsyncLocal`, das in die parallelen Schritte mitgeht), so dass der
  Prozessstarter (`NativeBuilder.Run`), der Linker und die Generatoren keinen weiteren Parameter brauchen. `DebugSession.CompileAsync` (spark) übersetzt so für die VM.
* **Fortschritt** (`IProgress<BuildProgress>`): `BuildProgress(Phase, Text, Done, Total)` mit `BuildPhase` `CompileFire` (der Linker meldet seine vier Schritte:
  Parsen, Namen, Typen, Bytecode), `PackageNatives` (die Natives von Packages und Bibliotheksprojekten für die VM, `PackageLibrary.Ensure`: *Building natives of
  package X*, bei mehreren je Paket gezählt - `PackageLibrary.CountBuilds` zählt die, die nicht gebaut sind, `n-1/N` beim Beginn, `n/N` am Ende; beim Start eines
  Programms in der VM, beim Packen und beim Bytecode eines Plugins), `GenerateC`, `CompileC` (linkage `static`/`shared`: `BeginCount` meldet 0/N, jede fertige Library eins mehr - N sind die Module,
  die nicht im Cache sind; linkage `source`: das C des Programms), `Link`, `Flash` (`Esp32Launch.BuildAndFlash(..., cancel, progress)`: die Schritte von ninja `[n/m]`
  und von esptool `(n %)` - hier gibt es nur die Ausgabe des Werkzeugs) und `Pack`. `Total` 0 heißt: ohne Zahl. Die Meldungen kommen in der Reihenfolge der Phasen
  (fällt ein Bau auf linkage `source` zurück, beginnt er neu bei `CompileFire`).
* **Log**: jeder Befehl (`gcc ...`) und jede Zeile seiner Ausgabe, sobald sie kommt; das `Log` des Ergebnisses ist wie bisher.
* **Abbrechen**: das Token des Monitors. Ein laufendes Werkzeug endet mit seinem ganzen Prozessbaum (`BuildProcess.Terminate`: erst SIGTERM an alle - gcc und ninja
  löschen dann, was sie gerade schrieben -, nach 2 s SIGKILL, auch für Kinder, deren Eltern schon weg sind; Windows: `Kill(entireProcessTree)`); die Teile im Prozess
  halten an ihrem nächsten Punkt (`BuildMonitor.Step`/`Checkpoint`) mit `OperationCanceledException`. `BuildSafe` gibt dann ein Ergebnis mit `Cancelled` zurück
  und löscht das Programm, wenn dieser Bau es schon zu schreiben begonnen hatte. Im Cache bleibt keine halbe Library: eine Library entsteht in einer temporären Datei,
  die ein abgebrochener oder fehlgeschlagener Bau löscht, und die Schnittstelle wird erst nach ihr geschrieben (siehe "Cache und Schnittstelle").
  Ebenso die Library der Natives eines Packages: sie entsteht in einem eigenen Ordner (`fire-pkgbuild-*`, danach gelöscht) und kommt über eine `.partial`-Datei mit einem
  Umbenennen in den Cache; ein Abbruch merkt sich keinen Fehlschlag (`.failed`), der nächste Lauf baut sie neu.

Getestet ohne Fenster (`FIRE_TESTS_ONLY=linkage`, `FIRE_TESTS_FILTER=cancel`): ein Bau mit linkage `static` und leerem Cache wird abgebrochen, während gcc die Module
übersetzt - gcc/cc1 laufen binnen Sekunden nicht mehr, kein temporäres File und keine Library ohne Schnittstelle im Cache, kein Programm; der nächste Bau in denselben
Cache gelingt, seine Phasen kommen in Reihenfolge, `CompileC` zählt 0..N, das Log hat die Befehle. `FIRE_TESTS_ONLY=projects`: die Phasen von Pack, ein abgebrochenes
Pack hinterlässt kein `.fpk`; ein Programm in der VM mit zwei Bibliotheken mit Natives in C: abgebrochen, während gcc die erste übersetzt - gcc läuft danach nicht mehr,
`OperationCanceledException`, keine Library (auch kein `.partial`/`.failed`); der nächste Lauf meldet `PackageNatives` nach `CompileFire` mit 1/2 und 2/2 und hat die zwei
Befehle im Log, ein dritter keine solche Phase mehr. **Nicht geprüft**: das Fenster selbst und die Statusleiste (spark ist hier nicht zu klicken), das Abbrechen von `idf.py` auf einem
echten ESP-IDF und Windows.

#### Bauzeiten (`FIRE_BUILD_TIMES`) und der Cache der Programme

**`FIRE_BUILD_TIMES`** (ohne die Variable wie `1`; `FIRE_BUILD_TIMES=0` schaltet es ab) schreibt die Zeit jeder Phase eines Baus auf die Fehlerausgabe (`[build-times] phase: N ms`, `fire.Native.BuildTimes`): das Frontend
(Präprozessor mit Imports und Preludes, Parsen, Namen, Typen, Bytecode, das Binden), jede Runde des C-Generators (mit der Zahl der Funktionen), das Zusammensetzen
der Datei, das Schreiben der Dateien und jeden Befehl des Compilers, dazu die Größe des C (Zeilen, KB, Funktionen); mit linkage `static` das Übersetzen der Module
(nebeneinander) und das des Programms. Mit `FIRE_BUILD_TIMES=0` wird nichts gemessen. forge-c nennt je Einheit und je Modul auch die **CPU-Zeit** des Compilers
(`wait4`, `GetProcessTimes`), je Lauf nebeneinander die Summe, die längste Kette und die Einheiten aus dem Cache der Objekte (NATIVE_SPLIT.md, 8.).

**Der Cache der Programme** (linkage `source`, `NativeBuilder.ProgramCache`): ein Bau, dessen Dateien und Befehle genau die eines früheren sind, nimmt dessen Programm,
statt das C noch einmal zu übersetzen - ein Bau ohne Änderung, nach einem Clean, ein Programm, das wieder gestartet wird. Der Schlüssel ist der SHA-256 über jede
Datei im Bauordner (das C des Programms, die Natives, die Runtime, das Plattformpaket), die Befehle (die Ordner des Baus neutral) und die Compiler (Pfad, Größe,
Zeit); ein Debug-Build auch über seinen Ordner (seine Debug-Informationen nennen die Dateien). Nur gcc, clang und TinyCC (ihr Ergebnis ist allein das Programm),
nicht mit `--stats`. Das geht, weil der Generator für dasselbe Programm dasselbe C schreibt (Byte für Byte). Die neuesten 8 Programme bleiben, in `programs/` des
Caches der Libraries (`FIRE_NATIVE_CACHE`, `ember cache clean`); `FIRE_PROGRAM_CACHE=0` schaltet ihn ab. Das Log sagt *taken from the cache*.

Gemessen (der Assistent, `tools/assistant/assistant.fire` mit ai, ui, windows, http, mcp: 417 655 Zeilen C, 1708 Funktionen; 4 Kerne, mit Last von außen):

| Phase | vorher | nachher |
|---|---|---|
| Frontend (Präprozessor, Parsen, Namen, Typen, Bytecode) | 2,3 s | 2,3 s |
| C-Generator (13 Runden, Zusammensetzen) | 225 s | ~25 s |
| Dateien schreiben | 0,1 s | 0,1 s |
| gcc -O2 (übersetzen und binden, ein Kern) | 225 s | 225 s |
| gcc -O0 -g (Debug) / -O1 / TinyCC | 39 s / 142 s / 1,0 s | |
| der ganze Bau (`forge build --engine native`) | 8 min 6 s | ~4 min (gcc), 31 s ohne Änderung (Cache) |
| linkage `static`, alle Module im Cache | baute nicht (isof_ fehlte; dahinter las JSON die Zahl einer List an Slot -1) | 24 s (Programm 22 MB statt 10 MB) |

Das Beispiel Docking (ui, ui.docking; 238 802 Zeilen C, 1013 Funktionen): der Generator 1 min 59 s -> 11 s, gcc -O2 1 min 58 s, TinyCC 0,4 s. In beiden
Programmen ist das C vorher und nachher dasselbe, Byte für Byte.

Der Generator verbrachte drei Viertel seiner Zeit in `LayoutOf`/`RawType` (`HasProperty` ging für jedes Feld jeder Klasse durch alle Klassen), den Rest in Suchen,
die nur die Deklarationen entscheiden (`DispatchNeedsDefaults`, `RestrictedMethodName`, `RestrictedField`), und im Kopieren der Zustände je Instruktion: alles
jetzt einmal je Name bzw. ohne doppelte Arrays. gcc verteilt seine Zeit über alle 29 000 Funktionen (die 40 größten sind 24 %), es ist die Menge des C; darum
kann ein großes Programm in mehrere Übersetzungseinheiten geteilt werden, die nebeneinander übersetzt werden (siehe unten, "Das C in mehreren Einheiten"). TinyCC übersetzt dasselbe C in einer Sekunde (`--toolchain tcc`: ein schneller Bau zum Ausprobieren, nur C - Natives in C++
nimmt es nicht); das Programm läuft aber langsamer: eine Schleife mit Rekursion, List, Strings und Objekten 0,30 s mit gcc -O2, 2,6 s mit TinyCC, 3,3 s als
Debug-Build mit gcc (-O0 -g), 7,5 s als Debug-Build mit TinyCC; 117 KB mit gcc, 181 KB mit TinyCC; die Ausgabe ist überall die der VM.

#### Das C in mehreren Einheiten (`"split"`, [NATIVE_SPLIT.md](NATIVE_SPLIT.md))

Ein großes Programm wird nicht als eine Datei übersetzt, sondern als mehrere Übersetzungseinheiten, die der Compiler nebeneinander übersetzt
(`FIRE_BUILD_JOBS`, sonst ein Compiler je Kern), dann gebunden: `fire_program.h` (Kopf: Schalter, `fire_rt.h`, Deklarationen), `fire_program.c` (der Zustand der
Runtime, die Daten, `fire_init`, `main`), `fire_program_hN.c` (die Helfer), `fire_program_N.c` (die fire-Funktionen, nach Modul, Quelle und Klasse gruppiert,
nach geschätzten Kosten geschnitten) und `fire_natives_<import>.c` (die Natives in C eines Imports, der für sich steht). Was eine andere Einheit braucht, ist
`FIRE_PS` (`hidden`) statt `static`, alles andere bleibt `static`; Strings, Typargumente und Tabellen haben eine Definition.

* `"split": "auto"` (Standard): geteilt mit gcc, clang (MinGW) und Emscripten ab 2 MB C; TinyCC, Open Watcom, `custom`, kleine Programme und **Publish**
  bleiben eine Datei. `"on"` teilt, wo die Toolchain es kann, `"off"` nie; `--split auto|on|off`, `FIRE_SPLIT=1/0` (Tests) vor allem.
* Die eine Datei ist Byte für Byte die von vorher; geteilt wird erst nach dem Generator, aus dessen Text (`ProgramSplit`).
* Der Assistent (gcc, 4 Kerne, mit Last): -O2 274 s -> 114 s, -O0 72 s -> 19 s für den Compiler; das Programm wird größer (-O2 10,3 -> 14,4 MB), weil jede
  Einheit die Runtime-Funktionen und Feld-Helfer, die sie nicht einbettet, selbst hat. Docking: -O2 126 s -> 70 s, -O0 34 s -> 14 s. Zahlen, Entscheidungen
  und was offen ist (Größe: LTO): NATIVE_SPLIT.md, Abschnitt 7.
* forge-c (NATIVE_SPLIT.md, Abschnitt 8): auch msvc teilt (`cl /c` je Einheit, `/Z7` im Debug-Build); die Einheiten sind Klassen
  (`fire_program_<modul>_<Klasse>.c`, die Helfer `fire_program_h_<name>.c`), die Namen im geteilten C kommen aus dem Inhalt (`fs_<modul>_<Klasse>__<Member>_<i>`,
  `K_<hash>`, `ta_h<hash>`), jede Einheit hat die Deklarationen, die sie benutzt, und der **Cache der Objekte** übersetzt nach einer kleinen Änderung nur die
  Einheiten, die sich geändert haben (spark: ein Bau ohne Änderung ~25 s statt 7 min, nach einer Zeile 1-2 von 26 Einheiten übersetzt, ~50 s).
* Die Runtime parst der Compiler nicht in jeder Einheit neu: der **vorkompilierte Kopf** (nächster Abschnitt).

#### Vorkompilierte Köpfe der Laufzeit (PCH)

Jede Einheit eines geteilten Programms (und eines Moduls in Einheiten, linkage `static`/`shared`) beginnt mit `#include "fire_program.h"`, und dessen erste
Zeilen - die Schalter der Runtime (`FIRE_TARGET`, `FIRE_EXCEPTIONS`, `FIRE_THREADS`, `FIRE_NDIMS`, `FIRE_INT32`, ...) und `#include "fire_rt.h"` - sind in
jeder Einheit dieselben: ohne PCH parst der Compiler die Runtime (16 000 Zeilen mit Plattformschicht, gcc ~0,5 s bei -O0/-O2, ~1 s auf einem belasteten
Rechner) einmal je Einheit. forge-c (`native/forge/build/pch.c`) übersetzt diesen **Vorspann** einmal zu einem vorkompilierten Kopf und gibt ihn den Einheiten
mit:

* gcc (auch MinGW): `-x c-header fire_pch.h -o fire_pch.h.gch`, die Einheiten mit `-include <ordner>/fire_pch.h` (gcc nimmt die `.gch` daneben); clang:
  `fire_pch.pch`, `-include-pch`; msvc: `cl /c /Tc fire_pch.c /Yc"fire_pch.h" /Yl- /FI"fire_pch.h" /Fp"fire_pch.pch"`, die Einheiten `/Yu /Yl- /FI /Fp` mit denselben
  Namen (`/Yl-`: keine Einheit verweist auf ein Symbol im Objekt von `/Yc`, das kein Programm und keine Library mitbindet - sonst LNK2011). Open Watcom, TinyCC, Emscripten und `custom`: kein PCH, ohne Meldung; ein Debug-Build mit msvc auch nicht (mit `/Z7` stünden die Typen des Kopfs im
  Objekt von `/Yc`, das jedes Programm mitbinden müsste). Ein Debug-Build mit gcc oder clang nimmt ihn (seine Debug-Informationen nennen die Kopien der Köpfe
  im Cache, die bleiben).
* Der Befehl, der ihn baut, ist der einer Einheit (dieselben Defines, `-O`, `-fwrapv`, `-std`, `/DFIRE_SPLIT_OPTIMIZE`, ...) mit dem Vorspann statt der
  Einheit; die Einheiten mit demselben Befehl und demselben Kopf teilen sich einen PCH (ein Schnellbuild hat zwei: das Programm mit `-O0`, die Natives mit
  `-O2`; die Module einer Library einen je Befehl).
* Der Vorspann wird danach im Kopf noch einmal gelesen: dieselben Makros, der Include-Guard von `fire_rt.h` überspringt den Rest - das C der Einheit ist
  dasselbe (gemessen: die Objekte mit und ohne PCH sind Byte für Byte gleich). **Einheit 0** definiert vorher `FIRE_RT_IMPLEMENTATION` und übersetzt wie
  bisher; Einheiten, die vorher nur Makros definieren, die keine Datei des Vorspanns nennt (`FIRE_NATIVES_UNIT` der Natives), nehmen ihn.
* **Im Cache, pro Nutzer, nicht in der Distribution**: `<FIRE_NATIVE_CACHE>/<ziel>/pch/<schlüssel>/` neben `objects/` und `programs/`. Der Schlüssel ist der
  SHA-256 über den Compiler (Art; Programm mit Pfad, Größe, Zeit), den Befehl (die Ordner neutral), den Vorspann (Modus, `#intwidth`/`#floatwidth`, der
  Stack-Wächter, was das Programm benutzt) und den Text jeder Datei, die der Vorspann aus dem Bauordner einbindet (`fire_rt.h`, `cc/`, `platform/`; die
  Systemköpfe stehen über den Compiler darin). Diese Dateien werden in den Ordner des Schlüssels kopiert und der PCH aus ihnen gebaut: feste Pfade (clang
  prüft sie beim Benutzen). Ein anderer Compiler, Schalter oder Kopf ist ein anderer Schlüssel - ein veralteter PCH wird nie genommen; die neuesten 16
  bleiben. Gebaut wird **beim ersten Bau, der ihn braucht** (mindestens zwei Einheiten, die nicht aus dem Cache der Objekte kommen), genommen, sobald er da
  ist; der Schlüssel der Objekte und der des Programm-Caches hängen nicht von ihm ab.
* **Bricht keinen Bau**: aus (`FIRE_PCH=0`, `"pch": false` in `fire.native.json`; `FIRE_PCH` geht vor), sein Bau scheitert (`failed.txt` im Ordner: nicht
  noch einmal versucht), eine Einheit übersetzt mit ihm nicht (sie wird ohne ihn noch einmal übersetzt; `broken.txt`: nicht mehr genommen), der Ordner
  lässt sich nicht schreiben - die Einheiten binden die Runtime als Text ein, und das Log sagt es einmal (`Precompiled header: off (FIRE_PCH=0) - the units
  include the runtime as text.`, `... built in N ms (<schlüssel>), used by N units.`, `... reused for N units`). `FIRE_BUILD_TIMES=1`: `[build-times]
  precompiled header: N ms`. Ein Plan (`forge buildplan`) zeigt den Befehl, der ihn bauen würde, vor den Einheiten (`<native-cache>/...`).
* **Im Voraus**: `forge prepare-headers [--toolchain t] [-t ziel] [--no-quick] [datei...]` baut die PCHs kleiner Programme der häufigen Formen (die Vorlage
  Terminal; Klassen, eine List und eine Ausnahme - oder die Dateien) für den Compiler des Rechners, normal und als Schnellbuild; spark ruft es am Ende der
  Vorbereitung des ersten Starts auf (`tools/spark/app/Prepare.fire`, Schritt `headers`, mit Fortschritt). Weil der Vorspann von dem abhängt, was ein Programm
  benutzt, deckt das nicht jedes Programm; die anderen bauen ihren PCH beim ersten Bau (~1 s).

Gemessen mit gcc 13 auf diesem Rechner (4 Kerne, mit Last von außen; `FIRE_BUILD_JOBS=1`, `FIRE_PROGRAM_CACHE=0`, `FIRE_SPLIT=1`, die Summe der Einheiten;
je zwei Läufe abwechselnd mit und ohne):

| Programm | Bau | ohne PCH | mit PCH | |
|---|---|---:|---:|---:|
| `tools/ember` (17 Einheiten, 16 nehmen ihn) | -O2 | 146,2 s / 137,9 s | 129,2 s (mit Bau des PCH, 1,0 s) / 138,1 s | ~-6 % (im Rauschen) |
| `tools/ember` | Schnellbuild (`--quick`: -O0, die Natives -O2) | 40,3 s / 43,4 s | 28,7 s / 29,4 s | -30 % |
| `tools/ember` | Debug (`-m debug`: -O0 -g, 19 Einheiten, 18 nehmen ihn) | 46,2 s / 43,9 s | 30,3 s (mit Bau, 1,1 s) / 28,5 s | -34 % |
| `tests/linkage/cli` (`FIRE_SPLIT_UNIT_KB=8`: 30 kleine Einheiten) | -O2 | 40,5 s | 28,9 s (mit Bau) / 30,1 s | -27 % |

Ehrlich: bei einem Release-Build (-O2) mit großen Einheiten gewinnt er wenig - dort ist die Optimierung des Programms die Zeit, das Parsen der Runtime
(~0,5-1 s je Einheit) ein kleiner Teil. Er lohnt sich, wo die Einheiten klein sind oder nicht optimiert wird: Schnellbuilds, Debug-Builds, viele kleine Einheiten,
die Natives der Packages (`fire_natives_filesystem.c`: 0,9 s -> 0,04 s).


#### Ziel `esp32`: Run und Debug auf dem Board (ROADMAP 8.6)

Mit dem Ziel `esp32` (Build-Leiste bzw. `settings.target`) machen F5/F10/F11 aus dem Programm ein **ESP-IDF-Projekt** in `bin/esp32-<modus>` (die Komponente, die
`build -t esp32` schreibt, in `main/`, daneben die `CMakeLists.txt` des Projekts, `Esp32Launch.WriteProject`) und rufen `idf.py [-p PORT] build flash` (mit
`export.sh`/`export.bat` von ESP-IDF; der Ordner kommt aus `IDF_PATH` bzw. `idfPath` der spark-Einstellungen - fehlt er, sagt spark das; die Ausgabe steht im
Build-Log, der erste Bau von ESP-IDF dauert Minuten). Danach öffnet spark die **serielle Schnittstelle** selbst (System.IO.Ports, `SerialFramedTransport`) und
startet das Board neu (RTS, wie `idf.py monitor`):

* **Port**: `"port"` in den Einstellungen des Projekts (`settings.port`) oder im Ziel von `fire.native.json` (`"targets": {"esp32": {"port": "/dev/ttyUSB0"}}`),
  sonst `ESPPORT`, sonst die einzige USB-Seriell-Schnittstelle des Rechners (Linux `/dev/ttyUSB*`, `/dev/ttyACM*`; macOS `/dev/cu.usbserial*`, ...; Windows die
  COM-Ports), sonst die, die esptool beim Flashen nimmt und nennt (`Serial port ...`). **Baud**: `"baud"` (Standard 115200).
* **In spark einstellen**: *Project Properties > Native & Toolchain > Board (ESP32)* (`settings.port`/`settings.baud`) und *Tools > Toolchain Settings > Target > Board*
  (`port`/`baud` des Ziels in `fire.native.json`): der Port aus einer Liste der seriellen Schnittstellen des Rechners (`Esp32Launch.SerialPorts`: die USB-Seriellen von
  `CandidatePorts` zuerst, dann die übrigen von System.IO.Ports; *Refresh* sucht neu) oder getippt, *auto*/leer schreibt keinen Schlüssel; die Baudrate aus den üblichen
  (`Esp32Launch.CommonBauds`, 115200 zuerst) oder getippt (keine Zahl: markiert, nicht übernommen). Der Ordner von ESP-IDF unter *Tools > Toolchain Settings > ESP32 Board*
  (`idfPath` in `spark-settings.json`, leer: `IDF_PATH`) mit Ordnerauswahl und der Prüfung `Esp32Launch.CheckIdf` (*idf.py found* - `export.sh`/`export.bat` und
  `tools/idf.py` sind da - oder warum nicht); die Projekteigenschaften zeigen diese Prüfung mit an.
* **spark in fire** (`tools/spark`, Remote in der Build-Leiste): flasht mit `idf.py -p PORT flash` und findet ESP-IDF selbst (`Spark.Services.EspIdfLookup`,
  `tools/spark/services/56_espidf.fire`): `spark.idfPath` (*Tools > Options > General*), ein exportiertes ESP-IDF (`IDF_PATH` und `idf.py` im `PATH`: so
  aufgerufen), `IDF_PATH`, die Installationen von EIM in `eim_idf.json` (die ausgewählte, sonst die höchste Version), dann die üblichen Ordner
  (`C:\esp\*\esp-idf`, `~/esp/esp-idf`, `~/.espressif/*/esp-idf`, `Toolchains/esp-idf` neben spark/forge, ...; die höchste Version) - gültig ist ein Ordner
  mit `tools/idf.py`, auch der Ordner `tools` selbst. idf.py läuft dann in der Umgebung von ESP-IDF, ohne `PATH`: Windows
  `powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command ". '<EIM-Skript oder export.ps1>' | Out-Null; ...; idf.py '-p' 'COM3' 'flash'; exit $LASTEXITCODE"`,
  sonst `bash -c '... . "$s" ...; exec idf.py "${a[@]}"' fire-idf <export.sh> <Argumente>` (Einzelheiten: [ESP32](../targets/esp32.md#how-spark-finds-esp-idf)).
* **Run** (Release/Performance): die Konsole des Boards im Output-Panel (Rahmen eines Debug-Builds werden ausgefiltert); unter dem Output-Panel ist eine
  **Eingabezeile**, deren Zeilen das Board als Standardeingabe bekommt. *Stop* schließt die Schnittstelle.
* **Debug**: ein Debug-Build (`FIRE_DEBUG_TRANSPORT_UART`, Hauptstack der Task 32 KB statt 16 KB) sagt beim Start `hello` über die Konsolen-UART und wartet 3 s auf
  den Debugger; spark wartet auf das `hello` (das Boot-Log davor kommt ins Output-Panel), schickt sofort den ersten Befehl und vergleicht die Hashes der Quellen
  (passen sie nicht: "das Board führt ein anderes Programm aus"). Dann ist es eine gewöhnliche Sitzung über `NativeDebugTarget.OpenFramed` - Haltepunkte,
  Schritte, Threads, Scopes, *Set Value...*, unbehandelte Ausnahmen; die Konsole zwischen den Rahmen und die Eingabezeile wie bei Run. *Stop* schickt
  `terminate` (das Board startet neu).

Getestet: `SerialFramedTransport` gegen ein Schein-Board über eine serielle Leitung im Speicher (`FIRE_TESTS_ONLY=debugger`: Boot-Log, verfälschter Rahmen, Rahmen
mitten in einer Konsolenzeile, Threads mit ihren eigenen Globals, Eingabe, ein zweites `hello`, kein `hello`), und Ende-zu-Ende ein Debug-Build auf
**QEMU** (`qemu-system-xtensa` von ESP-IDF, `-serial tcp:...,server=on,wait=on`: die Konsolen-UART ist ein Socket; Fälle "Native-Debugger: ESP32 (QEMU, UART)",
mit `IDF_PATH`, Projekt in `~/.cache/fire-tests/esp32-dbg`): das Boot-Log vor dem `hello`, ein Plan aus Haltepunkt, Step Over/Into/Out, Scopes, `this`,
Globals, unbehandelter Ausnahme mit `resume` gegen die VM, die Eingabe über die UART; dasselbe Programm ohne Debugger läuft nach 3 s allein, liest seine
Eingabe von der UART und endet an seiner Ausnahme. Ohne Fenster (`FIRE_TESTS_ONLY=projects`, "Board: ..."): `port`/`baud` des Projekts und eines Ziels und `idfPath`
bleiben beim Speichern und Laden (auto schreibt keinen Schlüssel), `CheckIdf` (kein Ordner, nur `export.sh`, mit `tools/idf.py`), die Liste der Ports und die Auswahl
von Port und Baud. **Nicht geprüft**: ein echtes Board (USB-Seriell-Chip, RTS-Reset, Port-Erkennung, `idf.py flash`) und die Klicks in spark (auch die neuen Felder:
die Dialoge sind hier nicht zu bedienen).

Getestet wird per **Differential-Test** (`fire.Testing`, Block "Native-Backend"): jeder Fall läuft in der VM und als erzeugtes
C++ (g++/clang++, mit `-Wall -Wextra`, ohne Warnung), die Ausgabe muss gleich sein.

## Zeilennummern: Kosten und Alternativen

(Analyse vom 13.12.2026 auf Wunsch des Benutzers: wie groß wäre der Aufwand, die Zeilen nicht mehr zur Laufzeit in den Rahmen zu schreiben, sondern aus einer
externen Karte zu ermitteln? Keine Umsetzung. Die Grundlage der Entscheidung für Schatten-Frames steht in STACKTRACE.md Abschnitte 5-7; hier kommen die Zahlen
von heute und die weiteren Varianten dazu.)

**Was heute geschieht.** Jede Funktion, die werfen kann, legt am Anfang einen Frame auf ihren Stack (`FIRE_TF_ENTER(TF, &kFI_fN[0])`: `prev`, `fn`, Zeiger auf
den obersten Frame - drei Stores und ein Load) und nimmt ihn vor jedem Verlassen ab (`FIRE_TF_LEAVE`: ein Store). Dazu kommt `TF.line = n;` vor jeder Quellzeile und
jedem Sprungziel (`TraceBeforeInstruction`), `TF.fn = &kFI_fN[k];` nur dort, wo eine Funktion Code aus mehreren Dateien hat (`<main>`), und die `#line`-Direktiven.
Funktionen, die nicht werfen können (`TraceCannotThrow`: nur Aufrufe von Funktionen ohne Frame), haben weder Frame noch Zeilen (`fib`).

**(1) Was `TF.line` kostet** (callgrind, gcc -O2, RELEASE-Build des Benchmarks, die Stores von `TF.line` und `TF.fn` aus dem erzeugten C gelöscht, sonst gleich;
Instruktionen, deterministisch):

| Programm | mit | ohne die Stores der Zeile | Anteil |
|---|---:|---:|---:|
| loop (Schleife in `<main>`, Typen bekannt) | 15,459 M | 15,459 M | 0 % |
| float | 5,859 M | 5,859 M | 0 % |
| lambda (1 Aufruf = 1 Zeile im Rumpf) | 228,46 M | 227,46 M | 0,4 % (1 Store je Aufruf) |
| method (`c.Inc()`, 1 M Aufrufe) | 14,46 M | 12,46 M | 13,8 % (2 Stores je Iteration - aber nur 2 von etwa 12 Instruktionen der Schleife; der Frame von `Inc` ist gcc-eingebettet) |
| list (1 M Elemente, Prelude) | 35,36 M | 35,12 M | 0,7 % |
| string | 16,46 M | 16,36 M | 0,6 % |
| alloc | 83,86 M | 82,66 M | 1,4 % |
| array (Zeilen in der Schleife von `<main>`) | 2,646 M | 2,526 M | 4,5 % |

Ein Store je ausgeführter Quellzeile (ein `mov` auf den Stack, keine Abhängigkeit); der Frame selbst (drei Stores, ein Load, beim Verlassen ein Store) ist die größere
Hälfte: STACKTRACE.md Abschnitt 5 misst ihn mit 2,0 % (gcc, Mittel der Benchmarks ohne `fib`), die Zeilen dazu mit 0,6 Punkten (2,6 % mit, 2,0 % ohne). Die Zeilen
sind also **0-4 % der Instruktionen, im Mittel unter 1 %**, und nur in Schleifen mit mehreren Zeilen sichtbar, die nicht in eine Funktion ohne Frame fallen. Bei
`fib` (+197 % mit Frame) hilft die Erkennung der Funktionen ohne Frame schon heute.

**(2) Wer die Zeile braucht.**

* *Stack-Trace einer Ausnahme* (`throwValueR`, einmal beim ersten Wurf): läuft über die Kette der Frames und kopiert `(fn, line)` je Frame. Die Zeile des obersten
  Frames ist die der Instruktion, die geworfen hat (auch ein Fehler der Runtime: `arrayGet`, Division durch 0); sie muss also **an jeder Stelle stimmen, die werfen kann**.
* *Debug-Build* (`fire_debug.h`): `FIRE_DBG_L(s, l, v)` schreibt `src`, `line` und die Variablentabelle in den Debug-Frame **und** prüft `g_dbgArmed` (Haltepunkte,
  Schritt, Profil `dbgProfHit`): hier ist die Zeile ein Haltepunkt, kein Trace, sie muss vor *jeder* Zeile ausgeführt werden. Das ist vom Release-Mechanismus unabhängig
  (zweiter Satz Frames `DbgFrame`) und bliebe bei jeder Variante.
* *Rückrufe* (`fire_cbCall`, Natives, Threads, `await`): der Frame des Natives und die Frames darunter werden über dieselbe Kette gefunden (`g_traceTop` je Thread/Task).
* *Absturzbericht* (`fire_crash`, Stack Overflow): liest die Kette ohne zu allozieren.

**(3) Varianten.**

| Variante | Idee | Gewinn gegenüber heute | Wo möglich |
|---|---|---|---|
| **A. Zeile nur vor Anweisungen, die werfen oder rufen können** (lazy) | der Generator schreibt `TF.line` nicht je Quellzeile, sondern erst vor der ersten ausgegebenen Anweisung der Zeile, die ein `FIRE_UW`/`Check()` hat oder ruft, und nicht erneut, solange die Zeile im geraden Ablauf dieselbe ist | die Stores der Zeilen reiner Rechnung (Schleife von `array`, `alloc`): bis 1-4 % Instruktionen, sonst nichts | **überall** (reines C); die Zeile bleibt richtig, weil jede Stelle, die werfen kann, ihre Zeile vorher bekommt |
| B. Statement-Zähler statt Zeile | `TF.pc = k` (ein Index in eine Tabelle Zeile/Datei je Funktion) statt `TF.line = n` | gleiche Anzahl Stores, kleinerer Code (16 statt 32 Bit, auf 16-Bit-Zielen 1 Byte weniger je Store) | überall; sonst nichts gewonnen, die Tabelle kostet Platz |
| C. Rücksprungadresse -> Zeilentabelle | kein `TF.line`; der Frame hält `__builtin_return_address(0)` (oder der Abwickler liest sie), die Zeile kommt aus einer Tabelle Adresse -> Zeile | die Stores der Zeile ganz; der Frame (prev, fn) bleibt, wenn man keinen Abwickler hat | nur gcc/clang (Labeladressen `&&L` hinter jedem Aufruf als Tabelle, GNU-Erweiterung) und tcc (versteht `&&L`, hat aber kein `.eh_frame`); **nicht** Open Watcom (dos16, win16, dos32, bios16), MSVC (keine Labeladressen), wasm (Rücksprungadressen nicht lesbar), ESP8266/ESP32 (Xtensa: Rücksprungadressen nur mit Windowed-Register-Spill zu lesen, ohne Datei/Zeile auf dem Gerät; nicht auf dem Gerät geprüft). Ein Fehler der Runtime *in* einer Instruktion hat keine Adresse hinter einem Aufruf: dafür bräuchte jede werfende Instruktion trotzdem eine Marke |
| D. Zeile aus `#line`/DWARF (`backtrace` + `-g1`) | kein Frame, keine Zeile zur Laufzeit; Abwickeln über `.eh_frame` (STACKTRACE.md Kandidat (c)) | beides: der Frame (2 %) und die Zeilen; `fib` ohne Sonderbehandlung | linux/macos mit gcc/clang, Windows mit DbgHelp+PDB. **Nicht** tcc, Open Watcom (alle DOS/Win16-Ziele), wasm, ESP32 (nur Adressen), freertos/sim. Der Wurf kostet das 15-fache; Inlining verändert die Zeilen (gcc gibt nicht die der VM); die Coroutinen der Tasks brauchen einen Abwickler über ihren eigenen Stack |
| E. Nur im Debug-Build (STACKTRACE.md (d)) | Release hat keinen Trace | alles | überall - aber der Fehler beim Benutzer hat keinen Trace; verworfen |

Auf den Zielen **ohne portablen Abwickler und ohne lesbare Rücksprungadressen** (Open Watcom: dos16, win16, dos32, bios16; wasm; ESP8266/ESP32 mit Windowed Registers; tcc
ohne `.eh_frame`) sind C und D nicht möglich; dort bliebe der Schatten-Stack mit `TF.line` (oder A/B). Eine Tabellenvariante wäre also ein **zweiter Mechanismus neben**
dem heutigen, nicht sein Ersatz: doppelter Code im Generator (Frames *und* Karten), doppelte Tests (STACKTRACE-Fälle in beiden), ein Cache-Schlüssel mehr.

**(4) Empfehlung.**

* **Externe Karten (C/D): nicht umsetzen.** Aufwand L (Generator: Labeltabellen oder DWARF-Auswertung je Toolchain, Runtime: Abwickler je Plattform, Debugger und
  Absturzbericht, Coroutinen, ein zweiter Satz Tests, ein Fallback für die Ziele ohne), erwarteter Gewinn höchstens die Zeilen (0-4 %, im Mittel unter 1 %) und, nur mit D, der
  Frame (2 %); dafür ein 15-mal teurerer Wurf, Zeilen, die vom Inlining abhängen, und Ziele, die nicht mitkommen.
* **A (lazy line) ist machbar: Aufwand S-M** (`TraceBeforeInstruction` schiebt die Zeile bis zur ersten Anweisung der Zeile, die `Check()`/einen Aufruf erzeugt; die Stelle
  für den Zustand "welche Zeile steht im Frame" muss an Sprungzielen und nach Aufrufen zurückgesetzt werden; die Tests `tests/cases/trace` und die Debug-Zeilen müssen gleich
  bleiben - im Debug-Build wird es ohnehin nicht angewandt). Gewinn: 1-4 % Instruktionen in Schleifen mit Zeilen reiner Rechnung (`array`, `alloc`), sonst nichts messbar.
  Ich würde es nur mit einem Benchmark umsetzen, der es zeigt; `array` läuft nach Teil 2 Punkt 1 (Globale des Hauptprogramms in C-Variablen) mit 59 statt 162 Instruktionen je Element (Schreiben + Lesen), die Zeilen sind dort mit 4,5 % ein größerer Teil des Rests.
* Der größere Hebel bleibt die Erkennung von Funktionen **ohne** Frame (`fib`: ×3) und das Einbetten kleiner Methoden durch gcc.

## Roadmap

1. **Sprachumfang**: Objekte/Felder/Methoden (Layout pro Klasse statt Dictionary), Strings, Arrays, Lambdas (Closure-Conversion),
   Einheiten-Algebra (Tabelle zur Übersetzungszeit, Konvertierungsfaktoren als Konstanten).
2. **Ownership**: Scopes, die besitzende Objekte halten, behalten eine Laufzeit-Scope-Kette (für die Destruktor-Kaskade); alle anderen
   bleiben aufgelöst.
3. ~~**Ausnahmen mit Resume**~~ - umgesetzt, siehe "Ausnahmen".
4. ~~**Threads, `sync`, Safe-Points** (`leave`/`terminate`)~~ - umgesetzt (`std::thread` oder FreeRTOS-Tasks + GIL), siehe "Threads" und "Plattformschicht".
5. **Bridges** (Variante A): eine C++-Implementierung mit C-ABI, die auch der C#-Editor per P/Invoke nutzt - IO und Time zuerst,
   dann Graphics (mit der eigenen Anzeige), zuletzt Devices.
6. **Optimierungen**: Typinferenz und Einheiten-Folding, Devirtualisierung (geschlossene Welt), Inlining, Scope-Elision.
7. **Zielprofil und ESP32**: Ziele (`--target`), `#if`, Stack-Analyse, Plattformpakete, ESP-IDF-Komponente.
8. **Editor**: `Run -> Build Native`, Toolchain-Erkennung.

## Umschalter und Ziele

Alles, was sich je nach Ziel ändert, hängt an **einer** Beschreibung des Ziels (Betriebssystem/Board, Float-Genauigkeit,
Stackgröße, verfügbare Bridges), die Übersetzer, VM und Editor teilen.

### Zielprofil - umgesetzt (Basis)

`TargetProfile` (`src/fire/Runtime/TargetProfile.cs`) beschreibt ein Ziel an einer Stelle; Linker, Generator und später der
Präprozessor lesen dasselbe:

| Feld | Bedeutung | `esp32` |
|---|---|---|
| `Name` | `--target`/`-t` auf der Befehlszeile | `esp32` |
| `Symbols` | Symbole für `#if` (SPEC 8.1.7) | `esp32`, `freertos` |
| `FloatWidth` | Standard-Genauigkeit von `float` | 32 |
| `DefaultStackBytes` | Standard-Stack eines `fire`-Threads | 8192 |
| `Imports` | welche `#import`-Bibliotheken es dort gibt | print, io, devices, time, reflection, linq (kein `graphics`/`windows`/`ui`) |
| `HalPackage` | Plattformpaket der C++-Runtime | `esp32` |
| `IsEmbedded` | kein Betriebssystem-Prozess (der Einsprung steht in `Native.Entry`: `app_main`) | ja |

Eingebaut: `windows`, `linux`, `macos`, `esp32`, `freertos`, `wasm`; `TargetProfile.Host` ist das Ziel der VM im Editor.

* **Rangfolge der Float-Genauigkeit:** `-f` > `#floatwidth` im Programm > Standard des Ziels > 64.
* **Rangfolge von `globalJobs`** (wann das Hauptprogramm seine Warteschlange abarbeitet, THREADING_DESIGN.md Abschnitt 7) genauso: `--global-jobs` >
  `globalJobs` des Projekts > `#globaljobs`/`#nosync` im Programm > `"globalJobs"` in fire.native.json > `safepoints`. Der Compiler schreibt den Modus als
  `SetAutoSync` an den Programmanfang; der Generator macht daraus `g_globalJobs = n` (und nimmt `ATTN_SECT` aus der Maske des Hauptprogramms, damit der
  Rücksprung einer Schleife in `sleep`/`sync` nichts prüft). Sichere Punkte nativ wie in der VM: `pollLoop()` am Rücksprung (Warteschlange nur in
  `safepoints`), `pollSignals()` am Funktionsanfang und nach einer wartenden Funktion des Hosts (nur Signale), `mainPoll(true)` in `Sleep` (auch
  `Sleep(0)`) und in den Wartefunktionen der Geräte (`blockUntilServing`); `g_noSyncDepth` sperrt sie in Destruktoren, Host-Diensten und
  `catch threads`/`catch terminate`, `g_jobDepth` in einem laufenden Auftrag.
* `Linker.CompileAndLink(..., target:)` lehnt `#import` einer Bibliothek ab, die es auf dem Ziel nicht gibt (Fehler beim Übersetzen, nicht
  erst auf dem Gerät).
* Der Generator schreibt `FIRE_TARGET`, `FIRE_TARGET_<NAME>`, `FIRE_HAL_<PAKET>` und `FIRE_DEFAULT_STACK_BYTES` in die Datei; für
  eingebettete Ziele den Einstieg `extern "C" void app_main(void)`. Die Plattformschicht der Runtime wählt später über diese Defines.
* Befehlszeile: `forge native skript.fire -t esp32 -o main.cpp`.

Zusätzliche Ziele (eigene Boards) stehen in der Zielkonfiguration `fire.native.json` (siehe "Zielkonfiguration"); `TargetProfile.Native` (`NativeTarget`) trägt dort, was der Bau braucht
(Plattformpaket, Includes, Defines, Einsprung, Compiler-Argumente). Eingebaut ist auch `freertos` (jedes Board mit FreeRTOS; der Einsprung `fire_start` wird vom Board aus einem Task aufgerufen).

### Float-Genauigkeit - umgesetzt

`#floatwidth 32|64` (SPEC 8.2.1), überschreibbar mit `-f 32|64`. **Die VM nutzt den Schalter genauso**: sie rundet jedes Float-Ergebnis,
jede Float-Konstante und jede Ganzzahl-nach-Float-Umwandlung auf 32 Bit und druckt die kürzeste 32-Bit-Darstellung. Für `+ - * /` ist
"in `double` rechnen und auf `float` runden" bit-identisch zur echten `float`-Rechnung (ein `double` hat mehr als 2p+2 Bit), die
Ergebnisse auf dem Desktop und auf dem ESP32 sind also gleich. Nativ ist `Real` dann `float` (`FIRE_FLOAT32`), auf dem ESP32 die
Hardware-FPU. Der Differential-Test deckt beide Genauigkeiten ab. Für das Ziel ESP32 ist 32 der Vorgabewert (kommt mit dem Zielprofil).

### Stackgröße der Threads

**Vorab ermitteln geht, solange das Programm nicht rekursiv ist** - sonst nicht:

* Der Generator kennt den Aufrufgraphen (geschlossene Welt: alle Funktionen, Methoden, Lambdas stehen fest). Für jeden Thread-Einstieg
  (`main`, jeder `fire`-Block) ist der Stackbedarf der **längste Pfad** durch diesen Graphen plus die Summe der Rahmengrößen darauf.
* Rahmengrößen: als sichere Obergrenze aus den Variablen der Funktion (16 Byte je `Value` plus Aufrufrahmen); genauer aus den
  Compiler-Angaben (`-fstack-usage` bei gcc/clang, auch im ESP-IDF), dann ist ein zweiter Durchlauf nötig.
* Aufrufe über Lambdas und virtuelle Methoden zählen konservativ alle in Frage kommenden Ziele (gleiche Parameterzahl bzw. Name).
* **Rekursion** (ein Zyklus im Graphen) hat keine statische Grenze. Dann gilt die vom Nutzer angegebene Tiefe oder der Standardwert.

Vorschlag für die Einstellung (Standard `auto`):

```
#stacksize auto          // Analyse; wo sie nicht geht (Rekursion): Standardwert, mit Warnung
#stacksize 6144          // feste Größe in Byte für alle Threads
#recursion 200           // geschätzte maximale Rekursionstiefe, damit "auto" auch rekursive Programme abdeckt
```

und `--stack auto|<Byte>`, `--default-stack <Byte>` auf der Befehlszeile (wie `-f` überschreibt die Befehlszeile die Direktive). Ein
Prolog-Test (`sp < Grenze` -> fire-Fehler statt stillem Überschreiben) macht eine zu knappe Größe diagnostizierbar; FreeRTOS liefert
mit `uxTaskGetStackHighWaterMark` die tatsächliche Nutzung, die ein Debug-Build ausgibt, damit man die Größe nachjustieren kann.

### Code abhängig vom Ziel

Zwei Ebenen, die zusammenarbeiten:

1. **In fire (Quelltext):** bedingte Übersetzung im Präprozessor,

   ```
   #if windows
       var port = "serial:COM3"
   #elif esp32
       var port = "uart:1"
   #else
       var port = "serial:/dev/ttyUSB0"
   #endif
   ```

   Die Symbole setzt das Ziel: Betriebssystem/Board (`windows`, `linux`, `macos`, `posix`, `esp32`, `freertos`), Engine (`vm`, `native`), `float32`;
   dazu `#define NAME` und `-D NAME`. Weil das Textersetzung vor dem Parser ist, werden nicht gewählte Zweige nie gelesen - sie
   dürfen auch Bridges benutzen, die es auf dem Ziel gar nicht gibt. Die VM setzt die Symbole für das Host-System selbst, damit
   dasselbe Skript im Editor und als Binary dasselbe tut (SPEC 8.1.7). Umgesetzt in `Conditional.cs` (Ausdrücke, `#if`-Stapel pro Datei)
   und `Preprocessor`; die Symbolmenge hängt an der `DirectiveRegistry`, `Linker.Engine`/`Linker.Defines` und `-D` füllen sie. *Noch offen:* der Editor
   graut nicht gewählte Zweige aus.
2. **In C++ (Plattformschicht):** siehe nächster Abschnitt.


### Bridges: ein C++-Interface, plattformabhängig angesteckt (Variante A)

Schichten, von oben nach unten:

```
fire-Programm  ->  Natives der Bridges (IO, Time, Devices, Graphics, später Hardware)
                     |  reine C++-Logik: Handles, IoPolicy, Paketprotokoll, Zeichenfunktionen
                     v
                   HAL-Schnittstellen  fire::hal::*   (abstrakte Klassen/Funktionstabellen, kein OS-Header)
                     |
        +------------+-------------+-----------------+
        v            v             v                 v
   platform/posix  platform/windows  platform/esp32   platform/mock (Tests)
                                  (die eigene Anzeige für Fenster und Eingabe auf dem Desktop)
```

* Die **Bridges** enthalten die Sprachanbindung und alles Plattformunabhängige; sie sehen nur die HAL-Schnittstellen.
* **HAL-Schnittstellen** (je eine kleine, ausnahmefreie Klasse, Fehler über Statuswerte): `Clock`/`Sleep`, `FileSystem`, `Console`
  (stdin/stdout/stderr), `SerialPort` und `SerialEnumerator` (Portnamen sind Sache der Plattform), `Thread`/`Mutex`/`Signal`
  (`std::thread` oder FreeRTOS-Tasks), `Window`/`Input`/`Framebuffer`, auf dem ESP32 zusätzlich `Gpio`/`I2c`/`Spi`.
* **Plattformpakete** implementieren sie und werden beim Bauen ausgewählt (CMake-Option bzw. `--target`); dadurch kostet die Schicht auf
  dem ESP32 nichts zur Laufzeit. Das heutige `loopback`-Gerät wird zur Mock-Plattform, mit der sich die Bridges ohne Hardware testen
  lassen.
* **C-ABI-Hülle** (`fire_bridge_*.h`) über den Bridges: der C#-Editor bindet dieselben Bibliotheken per P/Invoke an. Es gibt eine
  Implementierung, die C#-Bridges werden dünne Wrapper.

Reihenfolge: IO und Time (Dateisystem und Uhr), dann Devices, dann Graphics.

## Getrennte Übersetzung: `linkage` (ROADMAP 9)

Ein natives Programm entsteht normalerweise als **eine** C-Datei (`linkage` `"source"`, der Standard, Entscheidung 9.1): der Generator sieht das ganze Programm
(eine geschlossene Welt) und lässt weg, was es nicht erreicht. Mit `"linkage": "static"` (in `fire.native.json`, in den Einstellungen des Projekts oder
`--linkage static` auf der Befehlszeile) wird jede **Library** des Programms - das Prelude (`core`), jeder Import (`json`, `ui`, ein Package), jede Library des
Projekts - zu einer **statischen Bibliothek** (`.a`, mit msvc `.lib`), einmal gebaut und in einem Cache des Benutzers abgelegt; das Programm selbst wird bei jedem Bau
übersetzt und mit ihnen gebunden. Zwei Programme, die dieselben Libraries mit denselben Schaltern benutzen, teilen sich ihre Bibliotheken.

### Module

Die Quellen des gelinkten Programms tragen ihr **Modul** (`LinkedProgram.SourceModules`: `core` für das Prelude, der Import-Schlüssel für das Prelude eines Imports,
der Import-Name für die Dateien einer Library des Projekts, `null` für das Programm), dazu die Module, die ein Modul braucht (`ModuleDeps`: seine `#import`s, die
Referenzen einer Library). Ein Modul gehört zu der Quelle, in der sein Code steht: die Methoden einer `class extends List` von `linq` gehören zu `linq`, nicht zu `core`
(der Compiler merkt sich dafür die Quelle des Members, nicht die der Klasse - auch der Debugger zeigt sie jetzt in der richtigen Datei). Die Methoden einer
`class extends IFoo<T>` (SPEC 5.5.2) stehen in jeder Klasse, die das Interface implementiert, auch in solchen, die das Modul der Erweiterung nicht kennt: dann
gehören sie zum Modul der Klasse, wenn es das der Erweiterung braucht (`Data.Reader` von `data`, das `linq` importiert), sonst zum Programm.

* Eine **Library** wird von einem Generator erzeugt, der nur ihre Klassen und die der Module sieht, die sie braucht (`LibraryView`). Sie behält, was andere Module
  benutzen können - die öffentlichen und geschützten Member ihrer Klassen (ihre Schnittstelle ist die Wurzel dessen, was bleibt - §11; `protected` zählt dazu, eine
  Klasse eines anderen Moduls kann davon erben) -, ein privater Member bleibt nur, wenn ihr eigener Code ihn erreicht (mit Stufe 0 und mit `[Keep]` alle). Das
  ist Stufe 1 des Weglassens: so wird eine Library für `shared` und `plugin` gebaut, und für `static` in Stufe 1; in Stufe 2 und 3 baut `static` sie für das
  Programm (nur was es erreicht, "Größe des Programms", Absatz "Bibliotheken"; ihr Schlüssel im Cache nennt das); das Programm selbst lässt weg wie mit `source`. Sie nummeriert ihre Klassen selbst (nach Namen sortiert) und schreibt ihre Ids als `fire_mb_<modul> + k`. Member anderer Module ruft sie über
  **exportierte Namen** (`fx_<modul>_<Klasse>__<Member>_<i>`, aus dem Namen des Members abgeleitet - jedes Modul kommt auf denselben Namen). Statische Felder
  heißen `SFx_<modul>_<Klasse>_<Feld>`; das Modul der Klasse definiert sie.
* **Jedes Modul bedient seine eigenen Klassen** (Phase B2): seine Verteiler (`<modul>_call_X_n`), Feld-Helfer (`gf_x`/`sf_x`/`fp_x`), `is of` (`isof_X`), Operatoren,
  Klassen-Wertungen von Überladungen (`ovd_X`) und Typargumente von Objekten (`targOf_C_k`) erzeugt es für die Aufrufe seines eigenen Codes, mit einem `switch` nur über
  seine eigenen Klassen (eine Library zählt sie ab 0: `cls - fire_mb_M`; die Klassen anderer Module, die es mit Membern erweitert - `class extends List` von `linq` -
  hinter ihnen). Ein Objekt einer Klasse, die das Modul nicht kennt - einer Library, die es braucht, des Programms (auch eine Klasse des Programms, die von einer Klasse
  der Library erbt), später eines Plugins -, geht über die **Runtime**: jedes Modul schreibt für jede seiner Klassen eine Tabelle der Member, die sie selbst deklariert
  (`FireMembers` in fire_rt.h: Methoden nach Name und Zahl der Argumente, Felder nach Name - sortiert, binär gesucht), das Programm hängt sie in die
  Klassen-Deskriptoren (die Klasse zuerst, dann ihre Basen; zu einer Klasse auch die Tabellen der Module, die sie erweitern), dazu die Namen ihrer Kette und Interfaces
  und eine Funktion für ihre Typargumente. `fireFindMethod`/`fireGetField`/`fireSetField`/`fireIsOf`/`fireClassScore`/`fireTArgOf` gehen sie durch. Eine Zeile einer
  Tabelle ruft den Verteiler ihres Moduls für diese Klasse (`disp_X_n(k, ...)`): Überladungen, Defaults und Zugriffsprüfungen gelten wie bei eigenen Aufrufen
  (die Prüfung von `protected` fragt die Kette der Klasse des Aufrufers zur Laufzeit). Fehlt der Member, kommen die Fehler der VM (eine Klasse mit dem Member mit
  anderen Zahlen von Argumenten: ArgumentException mit ihrer Liste).
* Das **Programm** kennt als einziges Modul alle Klassen (eine geschlossene Welt): es ruft Member von Libraries direkt, wo der Typ es sagt (Devirtualisierung mit dem
  Wissen aller Klassen), erzeugt aber Verteiler und Feld-Helfer nur für seine eigenen Klassen. Es definiert die Klassen-Deskriptoren (A0, mit den Spalten oben), die
  JSON-Tabellen, die Liste der Reflection-Zeilen und die Debug-Tabellen. Die Tabellen seiner Klassen nennen nur die Member, die ein Modul beim Namen ruft (die **Needs**
  der Libraries: ihre Verteiler und Feldnamen; mit Reflect.Get/Call alle). Die Klassen, von denen eine Library Objekte anlegt, stehen in ihren Needs - nach der
  Klasse, deren Code sie anlegt oder aufruft (`MadeBy` in der Schnittstelle, `""`: der Code des Moduls selbst). Das Programm bekommt Deskriptoren nur für die Klassen,
  die es erreicht (`ReachLibraryClasses`): von seinen eigenen Klassen, den Klassen der Library-Member, die es ruft, und dem Code jedes Moduls aus, über das, was der
  Code jeder erreichten Klasse anlegt oder ruft (mit den Basisklassen). `Reflect.New` des Programms erreicht die Klassen, die es als Text nennt, und die mit `[Keep]`.
  Alle wie bisher: Stufe unter 3, `Reflect.New` in einer Library, JSON, Plugins, Debug-Builds, eine Schnittstelle ohne die Liste. `print("hi")` mit `static`:
  514 KB vorher, 441 KB jetzt; beim minimalen `ui`-Programm nichts (es erreicht die Klassen ohnehin) - dort bleiben die Methoden erreichter Klassen, die keiner ruft:
  die Verteiler und Member-Tabellen einer Library zeigen auf alle Methoden ihrer Klassen.
* **Reflection** je Modul: die Zeilen der Reflection-Tabellen (`RfClass` mit Membern und Attributen) und Reflect.New einer Klasse (`fire_new_<modul>_<Klasse>`) stehen
  in der Datei ihres Moduls; das Programm listet die Klassen, die es erreicht. Reflect.Get/Set/Call gehen über die Tabellen der Member (`fireGetField`, ...); Probes
  sehen die Setter jedes Moduls selbst nach, Reflect.Set auf ein Objekt mit Probes schreibt über den Namen (`probedSet` ohne Rohfunktion).
* **Zahlen, die erst das Programm festlegt**, liest eine Library aus Tabellen des Programms: Einheiten (`fire_units_<m>[k]`), Enums (`fire_enums_<m>[k]`), die Typen
  von `catch` (`fire_exct_<m>`, `HandlerInfo.typeMap`), die Quellen für den Debugger (`fire_dbgsrc_<m>[k]`, k ist die Stelle unter den Quellen des Moduls),
  die Basis ihrer Klassen-Ids (`fire_mb_<m>`), die Einträge der Arrays einer Klasse in `g_arrClasses` (`fire_arrc_<m>[k]`: ein `string[]` von `Split` in core,
  die Elemente einer `List<Data.Row>` von data - die Tabelle schreibt das Programm mit den Arrays jedes Moduls; in den statischen Tabellen einer Library, `TArg`
  und `JsonFieldInfo`, bleibt ihre Nummer und `arrMap` nennt `fire_arrc_<m>`). Was eine Library als JSON liest (`Json.Deserialize(text, name)` - data's
  `QueryList("Person", ...)`), sagt ihre Schnittstelle (`JsonReads`): das Programm behält dann die Klassen, die das Lesen machen kann, wie mit einer Datei.
  `FIRE_NDIMS` ist mit `static` fest 16. Die Module stehen in Dateien für sich: `FIRE_SPLIT` (der Zustand der Plattform, `FIRE_ONCE` - unter TinyCC der Schlüssel
  des Zustands eines Threads - lebt einmal in der Datei des Programms, nicht je Modul). Fire-Threads laufen in einem Programm aus Modulen ohne die GIL wie mit
  einer Datei (siehe "Threads": die Sperren der Pakete nach Namen, `FIRE_PKG_NAMED`; die DLLs von Windows mit Tasks, die Zeiger je System-Thread in der Runtime-DLL).
* **Natives in C** (Packages in C, die Bridges von graphics und windows) stehen in der Datei des Moduls ihres Imports, wenn sie für sich stehen: ihr C ruft keine
  Funktion der Natives eines anderen Imports des Programms und keiner ruft ihre (hash, compression, io, time; nicht graphics und windows zusammen - die Bridge von
  windows benutzt die Framebuffer von graphics -, nicht scene3d). Ihr Zustand gibt es so einmal; jedes andere Modul und das Programm rufen sie über die
  `fire_cn_<funktion>` ihres Moduls. Die anderen stehen in der Datei des Programms (die Libraries rufen sie über `fire_cn_` des Programms); ob sie in der Datei ihres
  Moduls stehen, ist Teil seines Schlüssels. Die **JSON-Engine** (`FIRE_JSON_IMPLEMENTATION`) steht in der Datei des Moduls, das sie ruft (`json`). Die Natives in
  C++ bleiben in `fire_natives.cpp` (die Thunks der Libraries kommen dazu).
* **Typisierte Natives in C** (`"parameters"` im Manifest, docs/packages/natives.md "Typed functions", `NativeCTypes`): ein direkter Aufruf (die Funktion steht in dieser
  Datei, `NativeIsHere`) gibt jedem typisierten Parameter die C-Zahl seines Slots (`NativeArgOf`: der Schatten, sonst das Feld des Values ohne Kopie - `.i`/`.f`
  laut statischem Typ, unbekannt `FIRE_NATI`/`FIRE_NATR`) und nimmt das Ergebnis als C-Zahl in den Schatten (int[64] bei `#intwidth 32` und ohne Skalare: ein
  Value). Sind alle Argumente typisiert, bleiben die Skalare vor dem Aufruf C-Zahlen (`TypedNativeCall`). Die `fire_cn_` der Module (`CnFunction`) und die Hülle
  der VM-Bibliothek (`PackageLibrary.GenerateCWrapper`) rechnen Values nachsichtig um (`fire_natI`, `toR`, `.i != 0`) und machen das Ergebnis wieder zum Value.
* **Schalter des Programms** (Ausnahmen, Threads, Reflection, Probes, Zeiger mit Grenzen, `try x.Take...`, JSON, ...) gelten für alle Module: jedes Modul wird mit
  der Vereinigung aller Schalter erzeugt (Fixpunkt über die Module); für jede Menge von Schaltern gibt es eine eigene Variante im Cache (Entscheidung 9.4). Was ein
  Schalter im Programm kostet, kostet er nur noch dort: die Reflection einer Library (`linq` benutzt sie) erzeugt im Programm keine Helfer mehr für die Klassen der
  Libraries.
* Kein Inlining über Modulgrenzen; eine Library ruft auch ihre eigenen Klassen über ihre Verteiler (eine Klasse eines anderen Moduls kann überschreiben). Eine LTO gibt
  es nicht (Entscheidung 9.5: optional, nicht umgesetzt). Die Bibliotheken werden mit einer Section je Funktion übersetzt (`-ffunction-sections -fdata-sections`),
  das Programm mit `--gc-sections` gebunden: der Linker lässt weg, was nichts erreicht.
* Ein Member, den das Ziel nicht übersetzen kann (fire-Threads auf wasm), wird in einer Library zu einer Funktion, die beim Aufruf mit dem Grund endet (mit `source`
  wäre er nicht erreicht worden).

### Cache und Schnittstelle

Der Cache liegt unter dem Ordner für Anwendungsdaten des Benutzers: `~/.local/share/fire/cache/native/<ziel>/<schlüssel>/` (Windows `%LOCALAPPDATA%\fire\cache\native`,
macOS `~/Library/Application Support/fire/cache/native`; `FIRE_NATIVE_CACHE` verlegt ihn). Der **Schlüssel** ist der SHA-256 über alles, wovon das C einer Library
abhängt: die Version des Generators (MVID von fire.Native, damit auch die Runtime), die Toolchain (Art, Compiler mit Größe und Zeit, C-Standard, Optimierung,
Argumente), das Ziel, Modus und Float-Breite, die Texte der Quellen des Moduls, die **ABI-Hashes** der Module, die es braucht, ihre Natives in C und die Schalter.
In einem Ordner liegen `<modul>.c` (für gdb und `#line`), `fire_<modul>.a` und die **Schnittstelle** `<modul>.fireiface` (JSON: `Format` - die Version des Formats,
heute 1 -, `Abi` - der Hash der Teile, die andere Module sehen: Klassen, Basis, Interfaces, Felder mit Layout, Art, Einheit, Typ und Zugriff, Member mit Parametern,
Typen, Zugriff und Defaults -, `Key`, die Schalter, die Klassen, die Exporte und die Needs). Die Schnittstelle wird zuletzt geschrieben: ohne sie gilt die
Bibliothek als nicht da. Eine Library, deren Code sich ändert, bekommt einen neuen Schlüssel; die Libraries, die sie brauchen, nur wenn sich ihr ABI-Hash ändert.
Deklariert das Programm eine Klasse einer Library neu (eine eigene `class Exception`), passen die Klassen nicht mehr zu einer Bibliothek im Cache, die ein anderes
Programm dort gebaut hat: bei `shared` (die Bibliotheken behalten ihre ganze Schnittstelle) nimmt der Bau `source` und sagt es. Bei `static` auf Stufe 2-3 werden die
Bibliotheken für das Programm gebaut (ihr Schlüssel enthält, was es erreicht, "Größe des Programms"): es bekommt sein eigenes core, mit seiner `Exception`.
`ember cache` zeigt Ort und Größe, `ember cache clean` leert den Cache.

**Feature-Stufe und Runtime im Schlüssel** (20.12.2026, DECISIONS.md Nachtrag 20.12.2026). Der Schlüssel einer Library enthält auch die
[Feature-Stufe](BYTECODE.md#formatversion-und-feature-stufe) der Runtime, für die sie gebaut ist (die höchste von `native/tables/features.def`), und den
Fingerabdruck der **Inhalte** der Köpfe der Runtime (`fire_rt.h`, `fire_rt_cpp.hpp`, `fire_json.h`, `fire_debug.h`, `cc/`, `abi/` und die Köpfe der Plattform -
derselbe, mit dem die Libraries der Packages gebaut werden, `nlFingerprint`); vorher nannte er nur die Version des Generators, eine geänderte fire_rt.h bei
demselben forge fand die alte Library im Cache. Ebenso der Schlüssel der Runtime-DLL (Windows) und der Konfiguration eines Plugins (`PluginHeadKey`).
Nativ übersetzter Code ruft die Runtime direkt (es gibt kein "benutzt dieses Feature nicht"): ein Modul und ein Plugin tragen deshalb die Stufe der Runtime,
für die der Generator sie geschrieben hat - `#define FIRE_FEATURE_LEVEL <n>` im Kopf jeder Datei eines Programms aus Modulen -, und das Programm lehnt eines
mit einer höheren Stufe ab, mit dem, was zu tun ist (unten bei `"shared"` und den Plugins). Mit `static` ist alles in einem Bau gebunden: dort sorgt der
Schlüssel dafür, dass nichts aus einem anderen Stand kommt.

**Prüfung über Modulgrenzen (E6003).** Die Module entstehen erst nach dem Frontend: forge liest das Programm mit allen Libraries und Paketen in einem Lauf (Parser, Resolver, Typprüfer)
und teilt dann die C-Dateien. Ein Zugriff einer Library auf ein Mitglied einer Klasse eines anderen Moduls, das es in dieser Fassung des Moduls nicht gibt (ein Paket im Store, das älter als die
Library ist, die es benutzt: `this.V.ReadOnly = x` gegen ein `readOnly`), fiel dabei nicht auf, weil der Typprüfer die Fehler der Quellen vor dem Programm nicht meldet - erst `MissingMemberException`
zur Laufzeit. Jetzt hebt der Typprüfer sie auf (`LinkMiss`) und der Bau endet mit **E6003** (Datei:Zeile des ersten Zugriffs, Modul, Klasse, Mitglied, der Weg: `forge install-standard`), mit
`source`, `static` und `shared` und in der VM gleich - vor dem Generator, also bevor eine Library gebaut wird. Ein eigenes Protokoll in der Schnittstelle (`.fireiface`) braucht das nicht: die Liste
stünde dort nur als zweite Abschrift derselben Tabelle, und was an einem fertigen Modul geprüft werden muss (Felder, Layout, Signaturen), prüft der ABI-Hash (`fire_abi_<modul>` beim Start,
`Library.Load`). Nicht geprüft: `any`, `Reflect.*`, JSON, Markup-Bindungen, Zugriffsrechte, Typen von Überladungen. docs/tools/errors.md „The link check“, docs/ROADMAP.md 24.

### Ziele

* **Desktop** (gcc, clang, TinyCC mit `tcc -ar`, MinGW mit `x86_64-w64-mingw32-ar`, msvc mit `lib`): das Programm wird mit den Bibliotheken gebunden, eine Library vor
  denen, die sie braucht.
* **wasm** (Emscripten): die Bibliotheken mit `emcc -c` und `emar`, gebunden wie oben.
* **ESP32** (Toolchain `esp-idf`, nur Dateien): die Module stehen als eigene Übersetzungseinheiten (`fire_<modul>.c`, ihr C aus dem Cache) in der Komponente;
  `idf.py` übersetzt sie in die Bibliothek der Komponente. Ein fertiges `.a` aus dem Cache wird dort nicht benutzt (das übersetzt die Toolchain von ESP-IDF mit ihren
  eigenen Schaltern).
* `"shared"` (Phase C): Linux und macOS mit gcc oder clang. Jede Library wird eine **Shared Library** (`libfire_<modul>_<schlüssel>.so`/`.dylib`, positionsunabhängig,
  eine eigene Variante im Cache), das Programm wird gegen sie gebunden und exportiert, was sie von ihm brauchen (`-rdynamic`: der Zustand der Runtime - auch die
  thread-lokalen Variablen -, die Tabellen und Thunks des Programms); die Bibliotheken liegen nach dem Bau **neben dem Programm** (`rpath $ORIGIN`). Jede Bibliothek
  nennt die Schnittstelle, mit der sie gebaut ist (`fire_abi_<modul>`: Formatversion und ABI-Hash), und die Feature-Stufe ihrer Runtime (`fire_level_<modul>`); das
  Programm prüft beide beim Start, vor allem anderen - die Stufe zuerst: „The library of the module 'X' needs fire feature level 14; this program supports up to 12 -
  build the program again with the fire that built the library.“, dann die Schnittstelle: liegt eine andere daneben, endet es mit „The library of the module 'X'
  does not fit this program …“ (beides Exitcode 70) statt abzustürzen. Andere Ziele und Toolchains (msvc,
  TinyCC, die Boards, wasm) bauen `static` und sagen es im Protokoll. Ein Debug-Build übersetzt die Shared Libraries mit `-O2`.
* `"shared"` unter **Windows** (MinGW: gcc oder clang, auch von Linux aus): jede Library wird eine **DLL**, die **Runtime eine DLL für sich**
  (`libfire_rt_<schlüssel>.dll`: der Zustand und die Funktionen von fire_rt.h - `FIRE_DLL_RUNTIME`; ihr Schlüssel ist der Hash des Kopfs der Dateien, also der
  Schalter und des Ziels). Eine DLL kann nur aus anderen DLLs importieren, über deren Dateinamen - nicht aus dem Programm:
  * Das Programm und die Module importieren den Zustand der Runtime (`FIRE_RT_DATA`: `__declspec(dllimport)`, in der Runtime `dllexport`; Funktionen `FIRE_RT_FN`).
  * Die **thread-lokalen Variablen** (`__declspec(thread)`/`_Thread_local` lassen sich nicht importieren) liegen in der Runtime-DLL in einem Block je Thread
    (`ThreadLocals`, wie bei `FIRE_TLS_STRUCT`); das Programm und die Module fragen sie mit `fire_tl()` danach (`g_unwind` ist dort `fire_tl()->g_unwind`;
    `__attribute__((const))`: einmal je Funktion).
  * Was die Runtime und ein Modul **vom Programm** brauchen - die Hooks der Header (`makeClassError`, `make…Error`, die JSON-Tabellen `jsonClassAt` …, die Klassen
    für den Debugger, `g_dimNames`), die Tabellen, die das Programm für ein Modul anlegt (`fire_mb_M`, `fire_units_M`, `fire_enums_M`, `fire_exct_M`, `fire_dbgsrc_M`, `fire_arrc_M`),
    die Reflection-Funktionen `rf_*`, die Thunks der Natives in C++ und die `fire_cn_` der Natives im Programm -, sind **Zeiger der DLL** (`FIRE_DLL_LINKED`: der Kopf
    der Datei schreibt `#define makeClassError (*fire_hp_makeClassError)`, eine Tabelle von Zahlen ist ein Array der DLL, auf das ihre statischen Tabellen zeigen).
    Jede DLL hat eine Funktion `fire_link_<modul>(find)`, die sie füllt: das Programm hat eine nach Namen sortierte Tabelle (`kHostSyms`, `fire_hostFind`) und ruft
    beim Start - nach der Prüfung der Schnittstellen, vor allem anderen - erst `fire_link_rt`, dann die der Module. Fehlt dem Programm etwas, das eine DLL braucht
    (eine fremde DLL daneben), endet es mit „… it needs 'X', which the program does not have …“ (Exitcode 70). Was eine Library vom Programm braucht, steht in ihrer
    Schnittstelle (`HostImports`).
  * Eine DLL wird nach ihrer Schnittstelle und der Runtime benannt (`libfire_<modul>_<hash>.dll`), nicht nach ihrem Schlüssel: die DLLs, die sie brauchen, importieren
    sie mit diesem Namen, ein neuer Bau ihres Codes behält ihn. Gebaut werden die Objektdateien nebeneinander, gebunden in der Reihenfolge des Plans (die Runtime
    zuerst, ein Modul nach denen, die es braucht; `-shared -static-libgcc -Wl,--export-all-symbols`); alle DLLs liegen nach dem Bau neben dem Programm, die Prüfung beim
    Start ist die von Linux (auch für die Runtime-DLL).
  * Ein Modul ruft Member, die ein Modul hinzufügt, das es nicht kennt (`Join` von linq auf `List` von core), über die Runtime (`miss_`, die Tabellen der Klasse) -
    nicht direkt: die Datei eines Moduls hängt nicht davon ab, welche Module das Programm sonst hat (sonst gäbe es einen Kreis core <-> linq).
  * Getestet mit MinGW (x86_64-w64-mingw32-gcc) unter Wine (`FIRE_TESTS_ONLY=linkage`: ein Projekt mit Libraries, Threads, Reflection, JSON, zwei Programme teilen sich
    die DLLs, eine DLL mit anderer Schnittstelle; `FIRE_TESTS_FILTER=boundaries`: Threads ohne die GIL, `fire with` in einer Bibliothek, Net.Channel). Wine von Ubuntu
    (9.0~repack) bricht mit gesetztem `TMPDIR` bei jedem Programm mit `free(): invalid pointer` ab (es gibt den Wert von `getenv("TMPDIR")` frei, wenn es den Ordner
    seines wineservers wählt): die Tests nehmen `TMPDIR` aus der Umgebung von Wine. **msvc** baut `static`: der C-Code hält sich an das, was msvc braucht (`dllimport` für Daten, Exporte der
    Runtime), aber die Tabellen des Programms zeigen in statischen Initialisierern auf Daten der Modul-DLLs (MinGW löst das mit seinen Pseudo-Relocations, msvc nicht),
    und die Exporte der Modul-DLLs bräuchten eine `.def`-Datei - nicht umgesetzt, ohne msvc hier nicht zu testen.
* **Laden zur Laufzeit** (Phase D a): `Library.Load(path)` / `lib.Get(name, signatur)` ([Native code](../language/18-native-code.md)) - die Klasse `Library` steht im Prelude
  (`fire.Standard.LibraryMethods`, eine native Funktion `__LibCall`). Die VM lädt mit `NativeLibrary` und ruft über einen Delegate, den sie für die Signatur baut (wie
  `#extern`; `VM.Library.cs`). Nativ lädt die Plattformschicht (`fire_plat_dlopen`/`fire_plat_dlsym`: `dlopen` unter POSIX, `LoadLibraryW` unter Windows, auf den
  Boards und im Browser keine); ein Aufruf geht über einen **Thunk je Signatur**: das Programm erzeugt einen für jeden Text des Programms (aller Module), der eine
  Signatur ist (`fire_lt_k`: die Argumente wie bei einem `extern`-Aufruf umgewandelt, die Adresse mit diesem C-Typ gerufen), und `fire_libThunk(signatur)` findet
  ihn (mit Modulen im Programm, bei `"shared"` unter Windows ein Hook). Eine Signatur, die erst zur Laufzeit entsteht, hat keinen: `Get` sagt es. Die Fehler wirft
  der fire-Code der Klasse (`LibraryException`, in VM und nativ gleich).
* **`release:`** (`lib.Get(name, signatur, release: "free")`): die Freigabefunktion der Bibliothek (`void(void*)`) wird bei `Get` in derselben Bibliothek gesucht
  (`__LibCall(2, ...)`). Ein zurückgegebener Zeiger wird im Prelude zu einem Objekt der Klasse `NativeHandle` (Adresse und Adresse der Freigabefunktion als Felder),
  sein Destruktor ruft `__LibCall(7, release, adresse)` - nativ direkt `((void (*)(void*))release)(adresse)`, ohne Thunk; einmal, weil ein Destruktor einmal läuft.
  Ein Argument, das ein `NativeHandle` ist, gibt seine Adresse (`NativeHandle.Arg` im Lambda, nur bei Signaturen mit Zeiger-Parametern; ein freigegebenes wirft
  die `DestroyedException`). Ein zurückgegebener String: der Thunk bekommt die Freigabefunktion als Parameter (`FireLibThunk(fn, args, release, list)`), kopiert
  den Text (`externResultString`) und gibt den C-Speicher gleich danach frei. `__LibCall(6, signatur)` sagt dem Prelude, ob das Ergebnis ein Zeiger oder ein String ist
  und ob ein Parameter ein Zeiger ist (`fire_libSigShape`).

### Plugins (Phase D b)

Ein **fire-Plugin** ist ein Library-Modul, das für sich gebaut und von einem laufenden Programm geladen wird (`Library.Load`, [Native code](../language/18-native-code.md)
"fire plugins"). Gebaut wird es mit `--linkage plugin` (oder `"linkage": "plugin"` im Projekt): die Klassen der eigenen Dateien des Programms werden das Modul des
Plugins (benannt nach dem Projekt bzw. der Ausgabe), alle anderen Module (core, die Imports, die Libraries des Projekts) sind die, die es braucht. Heraus kommen
`<ausgabe>.so` (`.dll`, `.dylib`) und `<ausgabe>.fireplugin`, der Bytecode für die VM (Entscheidung 9.8; für die VM übersetzt - `#if vm` -, mit den Namen seiner
Natives und den Schnittstellen der Module, wie die VM sie sieht).

**Der eigene Scope** ([PLUGINS.md](PLUGINS.md)): das Plugin legt `fire_pl_scope` an (ein `OwnList`); was seine Initialisierer liefern (`fire_pl_static`) und ein
unbeanspruchter Wert, der in eines seiner statischen Felder geht (`fire_pl_claim` hinter dem `SetStaticField` einer eigenen Klasse - aus einem Thread nach
`toMainGlobals`, in einer Sektion), gehört dorthin; `fire_pl_share` nimmt ihn beim ersten `fire` in die Domäne der Globals; `fire_pl_unload`
(`FirePlugin.unload`) zerstört ihn und setzt die statischen Felder auf `undefined` - für `lib.Unload()` (`__LibCall(8)`, `firePluginUnload`) und am Ende des
Programms (`firePluginsEnd`, das ein Programm mit linkage "shared" nach seinem globalen Scope ruft). Ein `Library.Load` nach dem Entladen lässt `init` noch
einmal laufen; ein zweites `Load`, während ein anderer Thread `init` laufen lässt, wartet darauf (`g_pluginIniting`).

* **Das Plugin** ist ein Modul mit der Rolle einer Library (`_plugin`): es nummeriert seine Klassen ab einer Basis, ruft die anderen Module über ihre exportierten
  Namen, bedient seine eigenen Klassen selbst. Was das Programm sonst für eine Library festlegt, legt es selbst an und füllt es beim Registrieren: `fire_mb_<p>`
  (die Id seiner ersten Klasse), `fire_exct_<p>` (seine Typen von `catch`, nach Namen), `fire_enums_<p>` (seine Enums, nach Namen), `fire_units_<p>` (seine
  Einheiten: eine Zeile `UnitInit` je Einheit über die Namen ihrer Dimensionen - `kPlDims` -, die Umrechnungsfunktionen der Einheiten mit `coerce to`/`from`, ob eine
  davon zu einer Einheit des Plugins selbst gehört, und die Einheiten, die ein Text nennen darf - die von fire, des Plugins und seiner Libraries). Dazu schreibt es die Deskriptoren seiner Klassen (wie das Programm: Destruktoren der Kette, ToString, `message`/`Ticks`, die
  Namen der Kette und der Interfaces, die Tabellen der Member - seine eigenen und die exportierten `fire_mem_<m>_<Klasse>` der Module seiner Basisklassen -, die
  Funktion der Typargumente), seine Reflection-Zeilen (mit Reflect.New: `RfClass.make`; die Metadaten seiner Klassen - `ClassMeta`: Typen, Parameter, Attribute -
  legt der Compiler für ein Plugin immer an, auch wenn es `reflection` nicht selbst importiert: das Programm erreicht seine Klassen per Reflection, `Linker.ClassMeta`), eine Funktion mit den statischen Initialisierern seiner Klassen (was sie
  anlegen, gehört dem globalen Scope) und `fire_module_info` (`FirePlugin` in fire_rt.h).
* **Registrieren** (`fireRegisterPlugin`, `Library.Load` ruft es über `__LibCall(5, handle)`, wenn die Bibliothek `fire_module_info` exportiert): geprüft wird nur über
  Hashes (Entscheidung 9.6) - die Schnittstelle jedes Moduls, das es braucht (`format:hash`, wie bei `"shared"`), muss die des Programms sein, und der Schlüssel der
  Konfiguration der Runtime (Generator, Köpfe der Runtime, Schalter der Module, Kopf der Dateien) der des Programms. Davor Format und Feature-Stufe (`FirePlugin.format`
  `FIRE_PLUGIN_FORMAT` 8 und `FirePlugin.level`, seit 20.12.2026): ein Plugin einer höheren Stufe, als das Programm kennt, sagt „... it needs fire feature level 14;
  this program supports up to 12 - build the program again with the fire that built the plugin.“; das Plugin für die VM (`.fireplugin`) trägt seine Stufe im Kopf
  seiner Programmdatei, die VM prüft sie wie bei einem Programm ([BYTECODE.md](BYTECODE.md#formatversion-und-feature-stufe)). Dann bekommen seine Klassen die nächsten Ids (`g_classDescs` wächst:
  kopiert und angehängt, die alte Tabelle bleibt für andere Threads), seine Typen von `catch` die Ids des Programms (ein Typ, den das Programm nicht kennt, eine neue,
  `excMatches` vergleicht ihn über den Namen der Klasse), seine Enums die Nummern des Programms (sonst neue), seine Reflection-Zeilen kommen in `g_pluginRf`, dann
  laufen die statischen Initialisierer. **Einheiten** (`firePluginUnits`): ihre Dimensionen bekommen nach Namen die Plätze des Programms in `g_dimNames`, eine
  Dimension, die das Programm nicht hat (`pears`, das `V` eines `prefixed unit Volt: V` des Plugins), einen freien Platz (`FIRE_NDIMS` ist mit `"shared"` 16 - reicht der
  Platz nicht, sagt `Load` es; `g_dimNames` ist dafür nicht mehr `const`); eine Einheit wird die des Programms mit denselben Dimensionen, Faktor, Offset und Symbol,
  sonst eine neue. Eine Einheit mit Umrechnungsfunktionen einer Library (dBm von `Api`) ist die des Programms, wenn es sie hat; eine des Plugins selbst ist immer neu
  (ihre versteckte Klasse gehört dem Plugin - hätte das Programm eine Klasse dieses Namens, lädt das Plugin ohnehin nicht), ihre Funktionen bekommen die nächsten
  Nummern in `g_unitTo`/`g_unitFrom` (kopiert und angehängt). Die Einheiten, die ein Text nennen darf (`"7in".ToFloat()`), kommen zu `g_textUnits`, wenn das
  Programm das Symbol nicht hat. Hat ein Plugin Dimensionen hinzugefügt (`g_dimsAdded`), schreibt die Runtime die Namen von Einheiten in der Ordnung der Namen wie
  die VM (`unitDimOrder`: Buchstaben ohne Groß/klein, dann klein vor groß), nicht in der ihrer Plätze. Ein zweites `Load` desselben Plugins gibt dieselben Klassen; ein anderes Plugin mit demselben Namen oder eine Klasse, die das
  Programm schon hat, ist ein Fehler. Die Fehler sind Texte, die `Library.Load` als `LibraryException` wirft („The plugin 'Kit' cannot be loaded: ...“).
* **Das Programm** (nur mit `"shared"`) ist eine offene Welt (`_openWorld`): keine Devirtualisierung ohne Prüfung (`DirectMethod`, `DirectAccessor`), keine
  Verteiler eines Interfaces (die allgemeinen gehen für eine fremde Klasse über die Runtime), `is of`, Feld-Helfer, Klassen-Wertungen fragen für Klassen nach den eigenen
  (`FIRE_PROG_END`) die Runtime; jede Klasse der Libraries hat ihren vollen Deskriptor (ein Plugin kann Objekte jeder Klasse anlegen), die Tabellen der eigenen
  Klassen nennen jeden Member (ein Plugin ruft sie beim Namen), `makeClassError` kennt jede Ausnahme der Libraries. Es sagt der Runtime, wogegen sie prüft
  (`g_pluginHost`: der Schlüssel der Konfiguration, die Schnittstellen seiner Module, die Namen seiner Typen von `catch`, unter Windows `fire_hostFind`), und
  `rf_find`/`rf_classes`/`rf_new` sehen die Klassen der Plugins. Neben das Programm schreibt der Bau `<programm>.firehost` (JSON: Ziel, Schalter, Schlüssel der
  Runtime, die Module mit Schnittstelle und Datei ihrer Bibliothek); `--host <programm>` baut ein Plugin mit diesen Schaltern (braucht das Plugin einen weiteren,
  sagt es der Bau). Ein Programm ohne `"shared"` exportiert nichts, was ein Plugin braucht: `Load` sagt, dass es keine Plugins laden kann.
* **Natives in C++** (der Ordner `native/` des Projekts des Plugins, ein Package in C++, das es importiert): eine Datei für sich (`fire_plugin_natives.cpp`: der
  Kopf seiner C-Datei, `fire_rt_cpp.hpp`, das C++ der Packages, deren Natives sein Code ruft, seine Thunks `fire_nat_<p>_k` - nicht die des Programms), mit dem
  C++-Compiler übersetzt und in dieselbe Bibliothek gebunden (Linux mit `-lstdc++`, MinGW mit `-static-libstdc++`). Sie sind die **eigene Kopie** des Plugins: ihr
  Zustand ist nicht der des Programms, auch wenn das Programm dasselbe Package importiert (Linux: mit `-fvisibility=hidden` übersetzt, wie es eine DLL ohnehin ist).
  Unter Windows sind die Zeiger auf das Programm (`makeClassError`, ...) die der C-Datei des Plugins: der Kopf der C++-Datei sagt `FIRE_DLL_LINKED_ELSEWHERE`, dann
  deklariert `FIRE_HOST_EXTERN` sie `extern` (die Hooks der Header sind dafür `FIRE_HOST_EXTERN` deklariert). Eine Ausnahme eines Natives (`fireError`) macht
  `makeClassError` des Programms - eine Klasse, die nur das Plugin kennt, wird so nicht geworfen (das Programm endet mit ihr). Für die VM baut der Bau ihre
  Bibliothek mit der C-ABI (`PackageLibrary`, wie für ein Package) und legt sie neben die `.fireplugin`-Datei; die nennt die Natives und ihre Bibliotheken
  (`PluginBytecode.PackageNatives`/`PackageLibraries`), die VM registriert beim Laden die, die das Programm nicht hat (`PackageNativeBinding`).
* **Natives in C** (ein Package oder eine Library mit `"language": "c"`): sie gehören dem Programm (wie bei `"static"`: ein Plugin ruft die `fire_cn_<funktion>` des
  Programms, oder die des Moduls, in dessen Datei sie liegen). Ein Programm, das Plugins laden kann, legt `fire_cn_` für **jedes** Native in C der Packages in seiner
  Datei an (`OpenWorldNativesC`; unter Windows auch in `fire_hostFind`), nicht nur für die, die seine Libraries rufen - ein Plugin darf eines rufen, das weder das
  Programm noch die Library ruft. Von graphics und windows nur die, die seine Libraries rufen. Fehlt dem Programm eines (es wurde vor der neuen Version des Packages
  gebaut), sagt `Load` es lesbar statt „could not be loaded“: unter Linux erkennt `libCall` `fire_cn_` im Text von `dlerror()` (`fire_plat_dlerror`) und gibt einen
  Text zurück, den `Library.Load` als `LibraryException` wirft; unter Windows meldet es die `fire_link_<p>` des Plugins beim Registrieren - dieselbe Meldung
  (`FIRE_PLUGIN_CNATIVE`: „... cannot be loaded: it calls the native function 'x' in C, which this program does not export to plugins ...“).
* **JSON** (das Programm hat `#import "json"`, dann hat es auch das Plugin - dieselben Schalter): das Plugin schreibt die Zeilen `JsonClassInfo` seiner Klassen und
  seine Typargumente (`FirePlugin.jsonAt`, `jsonNamed`, `jsonTargText`, `jsonTargFor`); die Einheiten der Felder sind die des Programms, sobald es registriert ist
  (die Tabellen der Felder sind nicht `const`, `fire_pl_init` setzt sie aus `fire_units_<p>`). `jsonClassAt`, `jsonClassNamed`, `jsonTArgText`, `jsonTArgFor` eines
  Programms, das Plugins laden kann, fragen für das, was nicht in seinen Tabellen steht, die Runtime (`firePluginJsonAt`, ...: die Plugins nach Id oder Namen) - so
  schreibt und liest JSON Objekte der Plugins (`"$type": "Kit.Settings"`, auch als Unterklasse einer Klasse einer Library), in der VM wie nativ.
* **Linux/macOS**: das Plugin ist eine Shared Library ohne Abhängigkeiten beim Linken; was es vom Programm und den Libraries braucht, findet der Lader im Programm
  (`-rdynamic`) und in den Bibliotheken, die es schon geladen hat.
* **Windows** (MinGW): die DLL des Plugins importiert aus der DLL der Runtime und den DLLs der Module des Programms (ihre Namen aus `.firehost`, `--host` ist dort nötig);
  was es vom Programm braucht, sind Zeiger, die seine `fire_link_<p>` beim Registrieren aus der Tabelle des Programms füllt (`fire_hostFind`; die Tabelle eines
  Programms, das Plugins laden kann, nennt auch die Basen aller Module und seine Reflection-Funktionen).
* **TinyCC** baut keine Plugins. Hat der Rechner es zum Bauen gewählt (es steht dort in der Reihenfolge vorn) und nennt niemand eine Toolchain, baut gcc oder
  clang des Rechners das Plugin, und das Protokoll sagt es („TinyCC builds no plugins: built with gcc instead.“); mit `--toolchain tcc` ist es ein Fehler. So baut
  auch spark seine Erweiterungen. Dasselbe gilt, wenn der Rechner MSVC gewählt hat und gcc (MinGW) oder clang da ist.
* **MSVC** baut keine Plugins: `--linkage plugin` lehnt die Toolchain ab („A fire plugin is a shared library: Linux and macOS with gcc or clang, Windows with
  MinGW …“), und ein Programm mit `"shared"` wird mit msvc `static` gebaut (keine DLLs der Module, keine Runtime-DLL, kein `.firehost`) - es kann also auch keine
  laden. Dafür bräuchte es DLLs der Module mit `__declspec(dllexport)`/Import-Libraries (`/LD`, `/IMPLIB`), dieselbe Laufzeit (`/MD`) für Programm, Module und
  Plugin und den vorkompilierten Kopf je DLL. Darum sind die Editoren von spark, die Plugins waren (`spark.hex`, `spark.image`), eingebaut (docs/spark/API.md
  „Built in or a plugin“); `tests/linkage/msvc-plan` prüft beide Meldungen.
* **VM** (`VM.Plugins.cs`): `Library.Load` einer `.fireplugin`-Datei (oder einer Bibliothek, neben der eine liegt) liest den Bytecode; beim Registrieren werden die
  Schnittstellen der Module verglichen (`ModuleInterface`, die Module des laufenden Programms - ein gepacktes Programm kennt sie nicht und prüft nicht), die Klassen
  in die des Programms gehängt (ihre Basisklassen sind die des Programms), die Nummern der Natives im Code nach Namen umgeschrieben, die statischen Initialisierer
  ausgeführt. Code, der Variablen der obersten Ebene seiner Datei oder `extern`/versuchbare Natives benutzt, lädt nicht (mit einer Meldung). Eine Einheit der VM
  trägt ihre Dimensionen und die versteckte Klasse ihrer Umrechnung beim Namen - nur die Einheiten, die ein Text nennen darf, kommen zu denen des Programms
  (`Unit.AddCustomUnits`; ein gepacktes Programm kennt seine Liste nicht und nimmt sie nicht auf).
* **`class extends` im Plugin** (einer Klasse einer Library - `class extends Api.Device`, der Name darf qualifiziert sein -, von `List`, eines Basistyps
  `string`/`int`/...): ein Plugin fügt **Methoden** (auch statische) und **Properties mit Rümpfen** hinzu; ein Feld (auch eine Auto-Property), ein Konstruktor,
  Destruktor oder Operator ist ein Fehler beim Bau (`PluginExtensionProblem`: „'class extends Api.Device' in a plugin (line 4): the field 'age' cannot be added
  ...“) - die Objekte dieser Klassen legt das Programm an, ohne Platz dafür. Nativ schreibt das Plugin für jede solche Klasse eine Tabelle der Member (wie sonst
  ein Modul, das eine Klasse eines anderen erweitert) und nennt sie in `FirePlugin.extClasses`/`extTables` (`FIRE_PLUGIN_FORMAT` 4); beim Registrieren kommen sie
  in `g_extTables` (kopiert und angehängt), und `fireFindMethod` sucht nach den Tabellen des Deskriptors in denen, deren Klasse in der Kette des Objekts steht
  (`isa`) - so finden die Verteiler des Plugins (über `miss_`), `any`-Aufrufe und Reflect.Call des Programms die Methoden auf jedem Objekt, auch einer Unterklasse
  im Programm. Basiswerte (`"x".Shout()` über `any`) fragt `fireFindValueMethod` nach `$string`, `$int`, ...; ist das Plugin das einzige, das einen Basistyp
  erweitert, ist `$int` eine Klasse des Plugins - sie wird nicht genannt und nicht gegen das Programm geprüft, ihre Tabelle ist eine Erweiterung wie die anderen.
  Fügt ein zweites Plugin dieselbe Methode (Name und Zahl der Argumente) hinzu, lädt es nicht („... it adds the method 'Tag' (0 arguments) to 'Api.Device', which
  has it already ...“). Die VM hängt die Methoden an die Klassen des Programms (die `.fireplugin`-Datei nennt sie: `PluginBytecode.Extensions`), vergisst die
  gefundenen Methoden aller Klassen (`RuntimeClass.ForgetFoundMethods`) und vergleicht die Schnittstellen der Module weiter mit denen, die das Programm vor dem
  ersten Plugin hatte. Dabei behoben: ein Programm, das Plugins laden kann, nennt in den Tabellen seiner Klassen **jede** Methode (`TableWants` kannte die
  offene Welt nicht) - eine Klasse des Programms, die eine Methode einer Library überschreibt, die nur ein Plugin ruft, rief vorher die der Library.
* Noch nicht: benannte Argumente in Aufrufen des nativen Programms auf Objekten
  eines Plugins (die Verteiler des Programms kennen nur seine Klassen - die Runtime bräuchte die Namen und Vorgaben der Parameter in den Tabellen der Member);
  msvc.
* **Debuggen** (ein Debug-Build des Programms mit `"shared"` und des Plugins, `-m debug` für beide; das Plugin wird dann mit `-O0 -g` übersetzt): die Zeilen des
  Plugins melden ihre Quelle über `fire_dbgsrc_<p>`, das jetzt nicht mehr konstant ist - `fireRegisterPlugin` ruft `fire_dbgPlugin` (fire_debug.h), das seinen
  Quellen die nächsten Indizes nach denen des Programms gibt (`FirePlugin.nsources`/`srcFiles`/`srcHashes`/`srcMap`, `FIRE_PLUGIN_FORMAT` 5), dem Debugger das
  Ereignis `sources` schickt und auf seine Haltepunkte wartet ([Debug-Protokoll nativer Programme](NATIVE_DEBUG_PROTOCOL.md)). Die Tabellen der Funktionen und Scopes braucht die Runtime nicht zu
  kennen: jeder Rahmen zeigt auf die seiner Funktion (`DbgFrame.fn`); die Namen der Felder seiner Klassen gibt das Plugin über `FirePlugin.dbgClass`. In der **VM** (hier die C#-VM, bis M1; die VM in C
  tut dasselbe, `vm_plugin.c`, [VM_C.md](VM_C.md#plugins))
  trägt die `.fireplugin`-Datei die Zeilentabellen ihres Codes (`Chunk.KeepLineTable`, in `DebugLocalNames` - die Form eines Chunks bleibt) und ihre eigenen
  Quellen (`PluginBytecode.Sources`); `LinkPlugin` schreibt die Quellindizes ihrer Zeilen auf die nächsten des Programms um (die Quellen ihrer Libraries auf 0) und
  meldet sie (`VM.PluginSourcesLinked`); `VmDebugTarget` hängt sie an `SourceFiles` an (`IDebugTarget.SourcesAdded`) und nimmt die Haltepunkte nach Datei in ihnen
  sofort in den laufenden `RunUntilBreakpoint` auf. spark gibt seine Haltepunkte auch nach Datei (`SetFileBreakpoints`), die Sitzung übernimmt die neuen Quellen.
  Getestet: `FIRE_TESTS_ONLY=linkage FIRE_TESTS_FILTER=plugindebug` (nativ: Haltepunkt im Programm, `sources`, Step Into in die Methode des Plugins, Scopes,
  `this` mit dem Feld des Plugins, Haltepunkt nach Datei im Plugin, Step Out) und derselbe Plan in `fire`, der VM in C ("Plugin-Debug (C-VM)"; der Plan in der C#-VM, `FIRE_TESTS_ONLY=debugger`, ist mit ihr weg).
  Nicht geprüft: das Fenster von spark (die Haltepunkte im Editor in einer Datei des Plugins), Windows.
* **Statische Felder** (22.11.2026, `FIRE_PLUGIN_FORMAT` 7): die statischen Initialisierer eines Plugins laufen in der Reihenfolge ihrer Abhängigkeiten, wie der
  Top-Level eines Programms sie hat (`CompiledProgram.StaticInitSequence` des ganzen Programms - vorher die Sicht des Moduls, die keinen Top-Level hat: es lief die
  Reihenfolge der Deklarationen). Was sie und das Plugin vor dem ersten `fire` in seine statischen Felder legen, teilt das erste `fire` mit den fire-Threads wie die
  eigenen des Programms: das Plugin schreibt `fire_pl_share` (`refShare` auf jedes seiner statischen Felder, `FirePlugin.shareGlobals`), `fire_shareGlobals` des
  Programms mit `"shared"` ruft `firePluginShareGlobals` (alle registrierten Plugins), ein Plugin, das nach dem ersten `fire` registriert wird, teilt gleich nach
  seinem `init`. Vorher blieben Texte und Lambdas in statischen Feldern eines Plugins ungeteilt (ohne die GIL: nicht-atomare Zähler in mehreren Threads).
* **Nur für die VM** (`NativeBuilder.WriteVmPlugin`, ohne native Bibliothek): spark lädt so die Treiber installierter Packages ([Devices](../devices/README.md), `PackageDriverAgent`).
  Das Prelude eines Imports ist die eigene Quelle des Plugins: `Linker.OwnImports` nennt den Import, seine Natives sind die des Plugins, sein Prelude wird nicht noch
  einmal eingefügt (was das Package verlangt, kommt wie sonst dazu). Die `.fireplugin`-Datei nennt seine Natives mit dem vollen Pfad der Bibliothek des Packages für die
  VM (`PackageNatives`/`PackageLibraries`; ein Pfad statt eines Dateinamens geht, `Path.Combine` mit dem Ordner des Plugins lässt ihn stehen).
* Getestet (`FIRE_TESTS_ONLY=linkage`, nur die Plugins mit `FIRE_TESTS_FILTER=plugin`): ein Projekt mit der Library `Api`, dem Programm (shared) und dem Plugin `Kit`
  - Interface, Basisklasse mit überschriebenen Methoden, Reflect.New/Get/Set/Call, Type.Of (auch `Fields()`/`Find` der Felder von Kit, das `reflection` nicht
  importiert), Ausnahmen beider Richtungen, Enum, statische Felder - nativ, in der VM und
  unter Windows (MinGW, Wine); eine andere Schnittstelle von `Api`, ein Programm ohne `"shared"`, andere Schalter. Das Plugin `Meter` mit Einheiten: eigene (neue
  Dimension, Faktor, Offset, eigene Umrechnungsfunktionen), dBm von `Api` (Umrechnungsfunktionen einer Library, auch im Programm), die von fire, Einheiten des
  Programms hinein und zurück (`ft`, `apples`), Texte mit seinen Einheiten, ein Name aus einer hinzugefügten und einer Dimension des Programms; dazu Natives in C++ im Ordner `native/` des Projekts
  (`std::string`, eigener Zustand, eine Ausnahme aus C++). JSON (ein Programm mit `#import "json"`, Kit und Meter dafür gebaut): Serialize/Deserialize eines
  Objekts von Kit (eine Liste, ein Feld mit einem Objekt des Plugins), `Json.Deserialize<Api.Device>` mit `"$type"` einer Klasse von Kit, Felder mit Einheiten von
  Meter - nativ, VM, Windows. `class extends` in Kit (Api.Device: Methode, Property, statische Methode; `string`, `int` - nur von Kit erweitert -, `List`) auf
  Objekten des Programms (eine Unterklasse, die `Speed` überschreibt) und des Plugins, über `any` und Reflect.Call; ein Feld - der Fehler beim Bau; ein zweites
  Plugin `Kit2` mit derselben Methode - die Meldung (nativ, VM, Windows). Natives in C (`CApi` mit `"language": "c"`): das Plugin ruft eines, das weder das Programm noch `CApi` ruft; eines, das das Programm
  nicht hat - die lesbare Meldung (Linux, Windows; die VM ruft es).

### Debuggen

Ein Debug-Build mit `static` debuggt wie sonst: jede Funktion einer Library hat ihre Tabellen (Variablen, Scopes) in ihrem Modul, ihre Zeilen melden die Quelle über
`fire_dbgsrc_<m>`, das Programm hat die Quellen, Globals und Klassen. Ein Haltepunkt in einer Datei einer Library des Projekts hält dort (Test `FIRE_TESTS_ONLY=linkage`).

### Der Bau der Module: schnell, nebeneinander, sparsam (forge-c, 2.12.2026)

* **`--quick`** gilt auch mit `static`/`shared`: das Programm und die Library-Module mit `-O0` (`--quick=1`: `-O1`), die Units der Packages
  (`native.units`) behalten die Optimierung der Toolchain. Der Stempel der Toolchain im Schlüssel einer Library enthält die Optimierung: eine schnelle und eine
  Release-Library liegen unter verschiedenen Schlüsseln im Cache und werden nie verwechselt. Release bleibt `-O2`.
* **Das Programm** wird geteilt wie mit `source` (`ProgramSplit`, docs/spec/NATIVE_SPLIT.md): `--quick` teilt immer, sonst entscheidet `"split"` (`auto`: ab
  2 M Zeichen C). Die Einheiten rufen die Natives ihrer Einheiten über `fire_cu_<funktion>` - `fire_cn_` sind die Thunks, die die Libraries rufen
  (`SharedNativeThunks`). Die JSON-Engine steht in der Einheit 0 nur, wenn sie nicht in einer Library steht. Nicht geteilt: DLLs (Windows) und die Aufrufe über
  Zeiger.
* **Große Libraries** von `shared` und `static` (auch mit msvc und MinGW; nicht als DLL) werden auch geteilt: ab 2 M Zeichen (`FIRE_SPLIT=1`: jede) und ohne
  eigene Natives in C (deren Deklarationen gingen in den Kopf), Klasse für Klasse wie das Programm (docs/spec/NATIVE_SPLIT.md, 8.); die Einheiten liegen im
  Ordner der Library im Cache, ihre Symbole über die Einheiten sind `hidden` und tragen das Präfix des Moduls (zwei Archive treffen sich beim Binden nicht).
  `shared` bindet die Objekte zur Library, `static` archiviert sie (`ar`, `lib.exe`). Der Schlüssel sagt `|split` (`|split-on`). Bei `spark` sind das `core`,
  `ui`, `pkg:ui.code`, `pkg:markdown`, `pkg:circuits.ui`, `spark.services`, ...; `pkg:circuits` (eigene Natives) bleibt eine Datei.
* **Der Cache der Objekte** (docs/spec/NATIVE_SPLIT.md, 8.): jede Einheit des Programms und der Libraries nach ihrem Inhalt in `objects/` des Caches; ein Bau
  nach einer kleinen Änderung übersetzt nur die Einheiten, deren Text sich geändert hat (die Namen des geteilten C kommen dafür aus dem Inhalt, die Einheiten
  sind Klassen). `FIRE_PROGRAM_CACHE=0` schaltet ihn ab, `FIRE_OBJECT_CACHE_MB` begrenzt ihn (2048).
* **Nebeneinander**: die Libraries, die nicht im Cache sind, ihre Einheiten, die Units der Packages und die Einheiten des Programms laufen in einem Pool von
  BuildJobs Compilern (`FIRE_BUILD_JOBS`, sonst die Kerne), die teuersten (nach der Größe ihres C) zuerst; eine geteilte Library wird gebunden, wenn alle ihre
  Einheiten da sind, das Programm zuletzt. Das Protokoll hat die Zeilen jeder Library zusammen in der Reihenfolge des Plans und „compiled side by side in … ms“.
  Erzeugt wird das C weiter nacheinander (die Runden der Schalter, `GenerateStatic`).
* **Speicher**: jede Library wird in einer **Region** des Kontexts erzeugt (`fcRegionBegin`/`fcRegionEnd`, util.c): was der Generator ohne Scratch anlegt, liegt
  dort und geht, wenn die Library fertig ist. Es bleiben ihre Schnittstelle - wie eine Library aus dem Cache sie hat (`InterfaceJson`, zurückgelesen mit
  `OutputOf`) -, ihr Schlüssel und die Teile ihrer Datei (malloc, bis die Datei geschrieben ist). Jede Runde des Programms hat ihre Region, die der letzten bleibt
  mit dem Plan. Caches der Arena (`fcScratchPause`) werden dort gefüllt, wo sie leben, ebenso der Store (`fcStoreLoad`); ein Schlüssel eines Wörterbuchs aus dem
  Scratch wird neben das Wörterbuch kopiert, nicht in die Arena. Der Hash der Natives eines Moduls (`NativeSourcesHash`, in jedem Schlüssel jeder Library, die es
  braucht) wird einmal je Modul berechnet, die gelesenen Quellen in einer Region. `FORGE_ARENA_POISON=1` macht eine beendete Region unzugänglich und meldet einen
  Wert einer Region in einer Liste oder einem Wörterbuch der Arena (die linkage-Gruppe läuft so durch). Ohne `-o` linkt ein Projektbau einmal für seinen Modus
  (`pjEffectiveModeName`): dieser Link wird danach freigegeben.

Gemessen mit spark (`forge build tools/spark/app/spark.fireproj --engine native`, 27 Module, 4 Kerne, eigener Cache je Lauf, forge-c und der größte cc1 alle 0,5 s):

| Lauf | vorher: Zeit | vorher: forge | nachher: Zeit | nachher: forge | nachher: größter cc1 |
|---|---:|---:|---:|---:|---:|
| `--quick`, leerer Cache | 1318 s | 4626 MB | 154 s | 656 MB | 888 MB |
| `--quick`, alle Module im Cache | 376 s | 1230 MB | 53 s | 593 MB | 390 MB |
| Release, leerer Cache | (wie `--quick`) | | 523 s | 684 MB | 1251 MB |
| Release, alle Module im Cache | (wie `--quick`) | | 141 s | 603 MB | 507 MB |

Vorher galt `--quick` nicht (alles `-O2`, eine Datei je Modul, nacheinander), Release war derselbe Bau. Zum Vergleich der Bau als ein Programm (`--linkage source
--quick`, mit `-o`): 137 s, forge bis 848 MB. Der Erzeugung bleiben etwa 50 s (kalt) bzw. 23 s (warm). tests/linkage/meet (`shared`, 4 Module): `--quick` kalt
85 s → 10 s, warm 8 s → 2 s; Release kalt 85 s → 30 s, warm 8 s wie vorher (das Programm ist klein: eine Datei).

### Aus einer Datei: `FIRE_MODULES=1`

Dieselbe Erzeugung in Modulen, aber alles in **einer** Datei (die Libraries hinter der Runtime, dann das Programm; die Namen einer Library haben den Präfix ihres Moduls):
mit `FIRE_MODULES=1` erzeugt jeder native Bau so (für die Tests: die native Gruppe läuft damit genauso). Ein Programm, das sich nicht teilen lässt, wird ganz erzeugt
(`FIRE_MODULES_LOG=<datei>` schreibt auf, welches - in der nativen Gruppe zwei: eines deklariert `class Exception` neu, eines `class Shape` neben der von `ui`).
Gelaufen ist die native Gruppe damit bis zu den Fenstern (402 Prüfungen, ~2 h - jeder Fall enthält das ganze Prelude); verschieden sind nur Prüfungen, die die
Form des erzeugten C ansehen (der eigene Verteiler eines Interfaces, die Größe des minimalen ui-Programms, der Name `fire_nat_1`), alle Ausgaben sind gleich.

### Messwerte

Gemessen auf dem Rechner dieser Sitzung (4 vCPUs, gcc 13 `-O2`, ohne ccache), Zeit des ganzen Baus mit `forge build`:

| Programm | `source` | `static`, erster Bau (leerer Cache) | `static`, zweiter Bau | Größe `source` / `static` |
|---|---:|---:|---:|---:|
| Phase B: CLI mit `json`, `linq`, `hash`, `compression` (9 Module) | 9-10,5 s | 51 s | 27-29 s | 226 KB / 2,5 MB |
| Phase B: `ui`-Beispiel (5 Module) | 98 s | 223 s | 85 s | 2,3 MB / 5,7 MB |
| **B2**: CLI | 9,7-10,4 s | 41-45 s | **6,5 s** | 226 KB / 2,7 MB |
| **B2**: `ui`-Beispiel (Samples/Graphics and UI/UI) | 100 s | 237 s | **16 s** | 2,3 MB / 6,5 MB |
| **B2**: `print("hi")` (nur `core`) | 2,7 s | 20 s | 3,6 s | 26 KB / 395 KB |
| **C**: CLI mit `"shared"` | 9,7-10,4 s | 60 s | 6,2 s | 226 KB / 285 KB + 3,8 MB in 9 Shared Libraries |

Die Ausgaben sind gleich. Die Bibliotheken eines ersten Baus werden nebeneinander übersetzt (so viele wie Kerne). Seit B2 übersetzt der zweite Bau nur noch,
was das Programm selbst ist: das C des CLI-Programms ist von 1,2 MB auf 214 KB geschrumpft (Verteiler und Feld-Helfer nur für seine Klassen, keine Reflection-Helfer
für die Klassen der Libraries, Natives von hash/compression/io/time und die JSON-Engine in ihren Bibliotheken), das des `ui`-Beispiels enthält im Wesentlichen
noch die Bridges von graphics und windows (sie gehören zusammen und stehen im Programm). Ein Programm nur mit `core` bleibt etwas langsamer als `source`: es
bindet eine Bibliothek, `source` übersetzt die paar Funktionen, die es braucht.
Die Programme sind größer: eine Library behält ihre Schnittstelle, ihre Tabellen nennen alle Member ihrer Klassen, und das Programm legt die Deskriptoren aller
Klassen an, von denen irgendein Code einer Library Objekte anlegt (ob dieser Code erreicht wird, weiß es nicht) - der Linker (`--gc-sections`) kann nur weglassen,
was keine Tabelle nennt. Näher an `source` käme `static` mit einer Erreichbarkeit über die Modulgrenzen (die Schnittstelle sagt je Export, was er ruft und anlegt)
oder einer LTO.

## WebAssembly (`wasm`) - Programme im Browser

`forge native programm.fire -t wasm` bzw. `forge build programm.fire -t wasm` baut ein Programm, das im Browser läuft. Das Ergebnis ist **eine** Datei
`out.html` (Standard), die sich so öffnen lässt - auch per Doppelklick aus einem Ordner, ohne Webserver: die WebAssembly-Binärdatei steckt in der Seite (`-sSINGLE_FILE=1`).

**Werkzeug:** Emscripten (emsdk; das Programm ist C: `emcc` mit `-std=gnu11`, denn `EM_ASM` braucht den GNU-Modus). Die Toolchain `emscripten` ist eingebaut und gehört zum Ziel `wasm`; `em++` muss im Pfad sein (nach `emsdk_env`). Argumente: `-fexceptions` (fire-Ausnahmen sind C++-Ausnahmen), `-sASYNCIFY` (siehe unten),
`-sALLOW_MEMORY_GROWTH=1`, `-sSINGLE_FILE=1`, `-sMINIFY_HTML=0`. Geprüft mit Emscripten 6.0 (Testgruppe `packer`: ein Programm unter node wie die VM, ein Fenster im Chromium der Testmaschine, headless).
Für eine eigene Seite: `toolchains` in `fire.native.json` mit `"extends": "emscripten"` und `args` bzw. `--shell-file`.

**Plattformpaket `native/platform/wasm/`:**

| | im Browser |
|---|---|
| Takt/`Sleep` | `Sleep` gibt den Thread mit `emscripten_sleep` (ASYNCIFY) an den Browser zurück: die Seite zeichnet und liefert Ereignisse, solange das Programm wartet. Eine Schleife ohne `Sleep`/Fenster-Ereignisse hält die Seite an, wie überall im Browser |
| Fenster (`windows`, `ui`) | fire's eigene Anzeige (`fire_display_web.h`) zeichnet in das Canvas der Seite; `Window.Tick`/`PollEvents` und das Zeichnen geben den Thread ebenfalls kurz zurück |
| Ton | Web Audio (`fire_audio_web.h`) |
| Dateien | das virtuelle Dateisystem von Emscripten (im Speicher; es lebt, solange die Seite offen ist) |
| Ausgabe (`print`) | in das Textfeld der Seite und in die Konsole des Browsers |
| Threads (`fire { }`, Actors) | nicht vorhanden: der Generator meldet es beim Übersetzen (`fire threads are not supported by the platform 'wasm'`) |
| Netzwerk, TLS, Geräte, GPIO, I2C, SPI, WiFi | nicht vorhanden (die `none`-Varianten: die Bibliothek meldet zur Laufzeit "not supported") |

`#if wasm` und `#if browser` unterscheiden den Code (SPEC 8.1.7). Die Genauigkeit von `float` ist 64 Bit wie am Desktop.

## ESP32 / FreeRTOS - weitere Besonderheiten

* **Speicher**: `Value` hat 16 Byte. Objektlayouts pro Klasse halten den Heap klein. Kein GC - die Ownership-Kaskade ist deterministisch.
* **Code im Flash**: erzeugtes C++ landet als normaler Code im Flash; String-Konstanten sind `static const` (Flash/DROM).
* `#extern "lib"` (dynamisches Laden) entfällt dort; `extern` wird zum statischen Bindungspunkt.
* **Debuggen**: ein Debug-Build hat den Agenten auf der Konsolen-UART (gerahmt, 3 s Wartezeit, die Standardeingabe des Programms geht durch den Agenten);
  spark baut, flasht und debuggt über `idf.py` und die serielle Schnittstelle - siehe "Ziel `esp32`: Run und Debug auf dem Board" und NATIVE_DEBUG_PROTOCOL.md.
  Ein generisches FreeRTOS-Ziel (`freertos`) debuggt gerahmt über stdio.

## Natives von Packages in der VM (Shared Library, C-ABI)

Die C++-Natives eines Packages ([Packages and ember](../packages/README.md), [Writing the natives of a package (C or C++) and connecting them to the prelude](../packages/natives.md)) laufen in der VM nicht als Fehler-Stub, sondern über eine **Shared Library**: `PackageLibrary` (fire.Compiler) erzeugt einen
Wrapper (`native/abi/fire_pkg_wrapper.hpp` + je Funktion ein Thunk), kompiliert ihn zusammen mit `fire_rt.h` (als C++, über `fire_rt_cpp.hpp`) in dem Modus `FIRE_LIBRARY` (`fatal`/`unsupported` werfen eine `FireFatalError`, statt das
Programm zu beenden; `runDestructors` ist leer) und den Quellen des Packages für die Plattform dieses Rechners (`platformSources`) mit dem Toolchain-Aufruf von `NativeBuilder.CompilerCommand(sharedLibrary: true)`.
Die Bibliothek exportiert die C-Schnittstelle aus `native/abi/fire_pkg_abi.h` (`fire_pkg_call` mit `fire_val`: Zahlen, Text als UTF-16, Arrays und Puffer werden kopiert). `fire`, die VM in C, lädt sie
(`native/vm/vm_pkg.c`, im gepackten Programm aus dem Payload; bis M1 `PackageNativeBinding` der C#-VM) und übersetzt `Value` <-> `fire_val`. Ein Package kann fertige Bibliotheken je Runtime-Identifier mitbringen (`native.libraries`).
Aufrufe in eine Bibliothek laufen unter einem Mutex (die Runtime darin ist nicht threadsicher). Nicht geprüft ist der Aufbau mit MSVC und auf macOS.
