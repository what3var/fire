# Typen der Prüfung im erzeugten Code

**Status: Vorschlag vom 25. Dezember 2026, nachgemessen und zum Teil gebaut am 26. Dezember 2026.** Gebaut sind Schritt 2 (die Fragen 1 bis 3 und das Speichern eines zerstörten
Objekts), die Pakete A, C und D ([gemessen](#gebaut-und-gemessen)) und **Paket B**: die Seitentabelle mit Zahlen, `bool`, `word`, Text, `char`, Enum und Klasse, der Prüfstand
`FIRE_TYPE_ASSERT` und der Vergleich nach Art ([Was gebaut ist](#was-gebaut-ist-paket-b)), dazu **G** (`foreach`) und **F** (kleine Funktionen ohne Trace-Frame), beide nur in
Programmen ohne Threads. Der zweite Eingang (**E**) ist nur gemessen und lohnt nicht ([warum](#gebaut-und-gemessen)). Was in welcher Reihenfolge lohnt,
steht in der [Rangliste](#rangliste), was am Prototyp schiefging, in der [Nachmessung](#nachmessung-vom-26-dezember-2026). Die offene Frage steht am [Ende](#offene-fragen).

Die Typprüfung von forge (`native/forge/typechecker*.c`) beweist Typ, Einheit und `defined` der Ausdrücke. Der Generator (`native/forge/gen/*`) leitet Typen aus dem Bytecode
noch einmal her, schwächer, und schreibt darum Prüfungen und `Value`s, die schon bewiesen sind. Dieses Dokument sagt, was verloren geht, was es kostet, was man nicht
glauben darf, und in welchen Schritten man es ändert. Grundsatz: „Der Compiler beweist, die Laufzeit wiederholt es nicht“ ([TYPING.md](TYPING.md)).

## Kurz

* **Empfehlung**: eine Seitentabelle je `FcChunk` (Adresse -> Typ des Werts oben auf dem Stapel), geschrieben von der Prüfung über den Compiler, gelesen vom Generator, der
  damit seine eigenen Typen verfeinert (**gebaut**). Ein zweiter, ungeprüfter Eingang danach lohnt nicht mehr ([gemessen](#gebaut-und-gemessen)).
* **Der Gewinn** (26. Dezember, mit Text, `char` und Enum in der Tabelle): 0 bis 43 % der Instruktionen, das UI-Programm 7 %; der zweite Eingang bringt höchstens weitere 0 bis
  23 % (nach F und G noch 0 bis 5 %). Schleifen über eigene Listen und Rechnen in Schleifen gewinnen nichts: dort hat der Generator die Typen schon.
* **Zuerst aber die Laufzeit** (gebaut): zwei kleine Änderungen in `fire_rt.h`, die keinen Typ brauchen, bringen 0 bis 10 % (ui 7 %) und bei einem `new int[n]` für ein
  `defined int[]` 42 bis 75 % des Programms.
* **Der größere Rest ist kein Typ**: ohne `leafAlive` (und die anderen Prüfungen, die `#performance` weglässt) bleiben weitere 10 bis 37 % weg, und kein Typ beweist, dass ein
  Objekt lebt.
* **Die VM**: Typen in der Programmdatei brächten höchstens 13 % (eine Schleife aus Ganzzahlen): weiter nicht machen. Zwischenspeicher in `vm_run.c` ohne neues Format (gebaut)
  bringen einem Suchbaum 13 %, Interface-Aufrufen 32 %.

## Was heute verloren geht

Prüfung -> Resolver-Tabellen (`FcResolveResult`) -> Compiler -> `FcChunk` -> Generator. Der Generator sieht keinen Baum, nur Bytecode.

| | Prüfung | Generator |
|---|---|---|
| Wo | `Infer` (typechecker2.c), ein Trichter für jeden Ausdruck; `fcNoteExprType` (typechecker4.c) merkt den Typ je `Expr*` | `StepFn` (gen/cppgenerator3.c), abstrakte Ausführung bis zum Fixpunkt |
| Weiß | Art, Klasse, Typargumente, Einheit, Breite, `defined`, Signatur eines Lambdas | Art, nullable, Einheit oder Klasse (ein `int` je Slot, `FgFlow.types`); keine Typargumente |
| Gibt weiter | „hier ist eine Prüfung nötig“ (`unitChecks`, `localGuards`, `checkWidths`, `overloadHints`, ...), nie „das ist bewiesen“ | - |
| Leitet neu her | - | `ReturnType`, `DispatchResultType`, `FieldTypeIn`, `JoinVarType`, `DeclaredValueType`, `FitsClassType`, `CAbiParams`, `NumberCopyArgs`, `Specialize` |

**Wie stabil ist der Typ je Ausdruck?**

| Frage | Antwort |
|---|---|
| Generics | einmal je Deklaration geprüft, nicht je Instanz: ein `T` bleibt offen. Kein Eintrag |
| Mehrfach geprüfte Ausdrücke (Lambdas bei Überladungen, `var`, Fixpunkte) | der letzte gewinnt heute. Für die Tabelle: verschiedene Ergebnisse -> kein Eintrag |
| Flusstypen (`x is of T`) | nur lokale Variablen und Parameter, bis zur nächsten Zuweisung; der Eintrag steht am Ausdruck, nicht an der Variable |
| Prelude, Packages | werden ganz geprüft, nur nicht gemeldet: die Tabelle gilt auch dort |
| Libraries mit eigenem C (linkage `static`, `shared`) | jede wird aus ihren Quellen übersetzt und hat ihre Tabelle; über die Grenze gilt nur, was in `.fireiface` steht |
| Plugins, Klassen-Metadaten | `deriveDefined` ist aus: `defined` nur, wo es erklärt ist |
| Quellen geändert zwischen Prüfung und Erzeugung, `forge serve` | kein Thema: Prüfung und Compiler laufen über denselben Baum im selben Lauf; die Tabelle liegt nur im Speicher |

**Drei Stellen, an denen es im C sichtbar ist** (ein Suchbaum mit `Node`-Parametern; alle drei gelten am 26. Dezember noch):

1. `OP_GuardTopType` und die Prüfung in `foreach` **vergessen** den Typ, statt ihn zu setzen. `Node at = this.root` macht eine Variable ohne Typ, und jedes `at.key` sucht das Feld
   über seinen Namen (`gf_key`).
2. Jede Funktion prüft Klassen- und nullable Zahlen-Parameter am Anfang selbst (`isof_Node`, `guardSlotV`), auch wenn jeder Aufrufer sie bewiesen hat.
3. Eine Methode mit C-Ergebnis wird über die `Value`-Hülle gerufen, sobald `CopyArgs`, `OverloadHint` oder `SetTypeArgs` davorsteht.

## Was es bringt

Die Messung vom 25. Dezember; die neuere mit mehr Arten in der Tabelle steht in der [Nachmessung](#nachmessung-vom-26-dezember-2026).

callgrind, Millionen Instruktionen, RELEASE, gcc -O2. **Tabelle**: Prototyp (Punkt 1 behoben und Seitentabelle), Ausgaben unverändert. **Ohne Wächter**: dazu alle
Klassenprüfungen und alle Prüfungen von `int`/`bool`-Slots weggelassen, auch die nötigen - eine **Obergrenze** für den zweiten Eingang. **Ohne `leafAlive`**: zusätzlich mit
`FIRE_UNCHECKED` übersetzt (`#performance`; darin sind einige weitere Handle-Prüfungen).

| Programm | heute | Tabelle | Ohne Wächter | Ohne `leafAlive` |
|---|---|---|---|---|
| Suchbaum | 102,6 | 98,5 (-4 %) | 88,9 (-13 %) | 80,1 (-22 %) |
| n-Körper (`Vec`, `Body`) | 35,3 | 35,0 (-1 %) | 36,6 (+4 %) | 25,8 (-27 %) |
| Interface-Aufrufe | 24,5 | 21,5 (-12 %) | 21,8 (-11 %) | 18,8 (-23 %) |
| Lexer | 33,8 | 32,2 (-5 %) | 31,6 (-7 %) | 28,3 (-16 %) |
| `Dictionary<string, int>` | 41,8 | 41,0 (-2 %) | 37,8 (-10 %) | 31,0 (-26 %) |
| linq | 305,1 | 288,7 (-5 %) | 281,2 (-8 %) | 254,9 (-16 %) |
| json | 106,8 | 106,5 (0 %) | 106,6 (0 %) | - |
| spark-Dienste (`TextDiff`, `OvDef.Scan`) | 39,9 | 37,7 (-5 %) | 37,6 (-6 %) | - |
| ui: 40 Zeilen zu 3 Elementen, 20 Bilder | 433,0 | 410,1 (-5 %) | 399,0 (-8 %) | - |

Die Programme aus `tests/bench/compare` (kleinere Größen):

| | fib | loop | float | array | list | alloc | method | lambda | string |
|---|---|---|---|---|---|---|---|---|---|
| heute | 1,52 | 14,43 | 11,43 | 4,44 | 215,1 | 40,8 | 1,73 | 3,33 | 75,9 |
| Tabelle | 1,52 | 14,43 | 11,43 | 4,44 | 215,1 | 40,8 | 1,73 | 3,33 | **59,6 (-21 %)** |
| Ohne Wächter | 1,52 | 14,43 | 11,43 | 4,44 | 213,5 | 40,8 | 1,73 | 3,33 | 59,7 |

* Eine Liste als typisierter Parameter (`listparam`): 225,4 -> 224,6 -> 211,0.
* Beim n-Körper wird das C ohne Wächter langsamer: gcc bettet anders ein. Unter 5 % ist eine Zahl aus einem Programm kein Beweis.
* **Größe und Übersetzen** (ui-Programm, 8,6 MB C): Tabelle: C -0,6 %, Programm -1,7 %, gcc 157 -> 161 s CPU (Streuung), Generator unverändert 3,8 s. Ohne Wächter: C -5 %,
  Programm -8 %, gcc 146 s.
* **Zahl der Stellen im C** des ui-Programms, heute -> mit Tabelle: `retain`/`release` 5856 -> 5640, `adopt`/`claim` 1807 -> 1577, `truthy` 925 -> 372, Rechnen über
  `add`/`ov_…` 346 -> 130, Zahlen-Wächter 2340 -> 2290, Klassenprüfungen 1171 -> 1169, `leafAlive` 6637 -> 6636. Die Tabelle nimmt also vor allem Boxen und Zähler weg;
  die Wächter nimmt erst der zweite Eingang.

Nicht gemessen: die Tests von `packages/ui`, ganz spark, clang, MSVC, und der zweite Eingang selbst (nur seine Obergrenze).

## Was man nicht glauben darf

**Gemessen.** Der Prototyp kann an jede Stelle der Tabelle eine Prüfung in das C schreiben, die einen falschen Typ meldet (912 Fälle aus `tests/cases/native`, RELEASE, TinyCC; zwei
davon ließen sich mit den Packages der Messung nicht übersetzen). Wo der Wert schon als C-Zahl vorliegt, prüft er nichts. Gefunden:

| Gefunden | Fälle | Was die Tabelle tut |
|---|---|---|
| Der Typ gilt erst **nach** der Prüfung, die hinter dem Ausdruck steht: `l[5]` einer `List<defined int>` ist `undefined`; das Ergebnis eines `int lambda<any>` kann `3m` oder ein Text sein | 5708, 5709, 6146, 6163 | Eintrag erst nach den Prüfungen, und keiner, wenn eine steht (dann kennt der Generator deren Typ); ein Element nie als `defined` |
| `true && five` mit `any five = 5` (lax) war 5, nicht `bool` | 0070 | seit 26.12.2026 ein Eintrag wie jeder andere ([Frage 2](#offene-fragen) umgesetzt: es wirft; nachgemessen: keine Meldung) |
| `word ^ -1` war ein `float`, die Prüfung sagt `word` | 2700 | ebenso ([Frage 3](#offene-fragen) umgesetzt: ein `word`) |
| `trust u` ist `undefined`, die Prüfung sagt `defined` | 3080 | `trust` wirft ([Frage 4](#offene-fragen)) |

Ohne die erste Regel hat der Prototyp in drei Fällen (5708, 5709, 6146) eine Ausnahme verschluckt. Mit allen Regeln: 0 Meldungen, und die
Ausgaben sind so wie ohne die Tabelle, bis auf einen Fall (4877), der eine zweite Regel zeigt:

**Ein bewiesener Typ heißt nicht „lebt“.** Der Generator ließ beim Speichern in ein Feld die ganze Prüfung weg, sobald er die Klasse kannte - auch die auf ein zerstörtes
Objekt. Das war auch ohne die Tabelle falsch, die es nur häufiger macht (behoben, unten):

```
class Hold {
  public Dog d
  public Dog e
  public undefined Move() { this.e = this.d }   // d zeigt auf einen zerstörten Dog
}
```

Die VM wirft hier `DestroyedException`, das native Programm speicherte den Wert (behoben 25.12.2026: das Speichern in ein Feld oder statisches Feld prüft bei
bewiesener Klasse noch, ob das Objekt lebt; Fälle `native/6453`, `6454`). Der Prototyp prüft beim Speichern, ob das Objekt lebt (Kosten in der Tabelle oben enthalten);
danach stimmen 4877 und die übrigen der 60 Fälle, die `DestroyedException` nennen; alle 912 liefen mit dieser letzten Änderung nicht noch einmal.

**Überlegt**, aus dem Code und [TYPING.md](TYPING.md) Abschnitt 5:

| Quelle | Kann der statische Typ falsch sein? | Prüfung, die bleibt, einmal |
|---|---|---|
| `any` in eine Deklaration mit Typ, Cast, `foreach` über `any` | nein, danach nicht mehr | beim Speichern (heute so); der Generator darf ihr Ergebnis dann glauben |
| `List<any>` als `List<int>` (rohe Form) | nein: andere Typen, die Zuweisung prüft | an der Zuweisung |
| Element vom Typ `T`, Ergebnis mit `T` | in der generischen Klasse offen, beim Aufrufer eingesetzt | am Speichern in den Behälter; ohne Typargumente (`generic List`) kein Eintrag |
| Dynamischer Aufruf, Reflection, Deserialisierung | der Rufer weiß nichts über die Parameter | der **geprüfte** Eingang der Funktion |
| Plugins, ältere Libraries, `extern`, Lambdas aus fremdem Code | ja | an der Grenze: der geprüfte Eingang; Ergebnisse von dort ohne Eintrag |
| Native mit erklärtem Ergebnis | nein, seit 26.12.2026: jeder erklärte Typ bekommt einen Wächter (typechecker3.c) | am Rücksprung des Natives ([Frage 1](#offene-fragen), umgesetzt) |
| Native ohne erklärten Typ | nein, es ist `any` | beim Speichern |
| Zerstörtes Objekt | der Typ stimmt, das Objekt fehlt | `leafAlive` bleibt vor jedem Zugriff |
| `x is of T`, danach ein Aufruf | nein: gilt nur für lokale Variablen, nicht für Felder, Globale, gefangene | - |
| Threads, `sync` | der Typ eines Slots ändert sich nicht, sein Leben schon | `leafAlive` mit der Leseseite der Domäne (heute so) |
| Einheit `any`, Dimension statt Einheit | die Einheit ist offen | kein Eintrag für die Zahl |
| schmale Ints, `raw` | der Wert passt, die Darstellung im Speicher ist eine andere | kein Eintrag; Breite prüft das Speichern |
| Ausnahme unterwegs | der Slot ist `undefined`, solange abgewickelt wird | der Eintrag gilt erst nach der Prüfung auf Abwicklung |

## Entwurf

| | A: Seitentabelle (**empfohlen**) | B: typisierte Zwischenform | C: nur zweiter Eingang |
|---|---|---|---|
| Was | `FcChunk.typeNotes`: Adresse -> Typ | der Generator liest einen typisierten Baum oder SSA statt Bytecode | der Generator bleibt bei seinen Typen, bekommt aber `fN_u` |
| Aufwand | klein: der Prototyp hat etwa 100 Zeilen | sehr groß: `gen/*` neu, zwei Wege bis alles umzieht | mittel |
| Gewinn | 0 bis 21 % | derselbe plus was gcc nicht selbst findet; nicht gemessen | wenig ohne A: der Aufrufer kennt die Typen seiner Argumente oft nicht |
| Risiko | ein falscher Eintrag liest falschen Speicher; mit der Prüfung unten findbar | der Generator ist die Semantik der Sprache, jede Ecke ist neu zu beweisen | gering |
| VM, Debug-Builds | unberührt | unberührt | unberührt |

B lohnt nicht: was nach A und dem zweiten Eingang übrig bleibt, ist Lebensdauer und Besitz, und die löst eine andere Form des Codes nicht.

**Die Tabelle.**

* Der Compiler schreibt einen Eintrag nach dem Code eines Ausdrucks, wenn dieser einen Wert hinterlässt. Eine Zuweisung als Anweisung hinterlässt keinen: ein Eintrag
  dort beschreibt den Slot darunter (im Prototyp passiert, darum bekommen Zuweisung und `++` keinen).
* Der Eintrag steht nach den Prüfungen des Ausdrucks und nur, wo der Typ ein Beweis ist ([oben](#was-man-nicht-glauben-darf)).
* Eingetragen wird nur: `int`, `float` ohne Einheit und in der Breite des Programms, `bool`, `word`, `string`, `char`, Enum, Klasse, Interface; jeweils mit oder ohne `defined`.
  **Keine Arrays**, und Typargumente nur getrennt von „diese Liste hat die Funktion selbst gemacht“ ([warum](#was-der-prototyp-falsch-machte)).
* Der Generator nimmt den Eintrag nur, wo er selbst **nichts** weiß. Ein eigener Typ gewinnt immer.
* Sie liegt nur im Speicher von forge: kein neues Format der Programmdatei, keine Feature-Stufe.

**Der zweite Eingang.** `fN` prüft seine Parameter und ruft `fN_u`; `fN_u` hat keine Prüfung am Anfang. Ein Aufruf mit bewiesenen Argumenten geht direkt zu `fN_u`, alles andere
(dynamisch, Reflection, Lambdas, Plugins, Libraries) weiter zu `fN`. Ein Objekt muss dabei noch leben (SPEC 2.5):

```c
s0 = FIRE_LIKELY(leafAliveP(&s1)) ? f12_u(self, s1) : f12(self, s1);
```

Der seltene Fall nimmt den geprüften Eingang: Ausnahme, Ort und Stack-Trace bleiben gleich.

**Wie man es prüft.** `FIRE_TYPE_ASSERT=1` (nur für Tests) schreibt an jede Stelle, an der ein Eintrag gilt oder eine Prüfung entfällt, die Prüfung mit einer Meldung. Damit läuft
die Konformität von `tests/cases/native` mit TinyCC; jede Meldung ist ein Fehler der Typprüfung oder eine Regel, die in der Tabelle fehlt. Dazu ein Lauf mit ASan.

## Was gebaut ist: Paket B

| Teil | Wo |
|---|---|
| Die Prüfung merkt den Typ je Ausdruck: `FcTypeNote` (Art, `defined`, Name der Klasse) in `FcResolveResult.typeNotes` | `TypeNoteOf`, `fcNoteExprType` (`typechecker4.c`) |
| Der Compiler schreibt ihn hinter das Code-Stück des Ausdrucks: `FcChunk.typeNotes` | `NoteType` (`compiler2.c`), `fcChunkNoteType` (`bytecode.c`) |
| Der Generator liest ihn, wo sein eigener Typ „unbekannt“ ist | `RefineByNote`, `NotedType` (`gen/cppgenerator3.c`) |
| Der Typ überlebt seine Prüfung: Klasse, Interface, `string` | `GuardedType` (`gen/cppgenerator8.c`) |
| Drei neue Arten im Generator: `KindStr`, `KindChar`, `KindEnum` | `gen/cppgenerator.c` |
| `==` und `!=` zweier Texte, `char`, Enums, Objekte; `<` von `char` und Enum | `xSameKindCondition` (`gen/cppgenerator6.c`) |
| `s.Length` und `s[i]` eines Texts an der Stelle | `gen/cppgenerator7.c`, `gen/cppgenerator8.c` |

Die Tabelle gibt es für jeden nativen Build, der kein Debug-Build ist, aus einer Datei wie aus einem Projekt. Die VM und die Programmdatei sehen sie nicht.

**Kein Eintrag, oder einer ohne `defined`:**

* Arrays, `any`, Typparameter, Lambdas; Zahlen mit Einheit oder eigener Breite (`int[8]`, `byte`); Typargumente (`List<int>` steht als `List` in der Tabelle: Paket G).
* Zuweisung, `++`, `??`, `try`, `await`, `throw`, `trust x`, `x ^ y`. Ein Ausdruck, den die Prüfung mehrmals mit verschiedenem Ergebnis ansieht.
* `defined` nur, wenn der Typ es für immer sagt: nicht für ein `var`, das bisher `defined` ist, nicht für ein Element.
* **`int` und `float` in einem Programm mit schmaleren Zahlen** (`#intwidth 32` oder 16, `#floatwidth 32`): der Typ von `big * 2` ist auch dort `int`, der Wert ein `int[64]`, wenn `big`
  eines ist. Der Prüfstand hat das gefunden (1580, 2940, 3110, 6481, 6519, 6520). Klassen, Texte, `bool` und `word` haben auch dort Einträge.
* **Ein Feld, das eine abgeleitete Klasse noch einmal deklariert** (zwei private Felder sind zwei Felder, `TC074`), ist dasselbe Feld an derselben Stelle im Objekt. Ein anderer Typ ist seit 29.12.2026 ein Buildfehler (`TC041`, auch in einem Package):
  vorher las der native Code dort eine falsche Zahl. Das ganze Programm verliert seine Tabelle darum nirgends mehr; nur ein Debug-Build hat keine.
* **Ein Programm mit `resume`** hat seine Tabelle (seit 29.12.2026): eine Anweisung, die geworfen hat, wird ganz verlassen, und was eine Deklaration, ein Feld oder ein Ergebnis dann hat, ist ein Wert
  seines Typs (SPEC 7.5; Fälle 6543, 6618). Der Code am Ende der Funktion legt ab, was die Stelle hat ([BYTECODE](BYTECODE.md#die-stellen-für-resume), Fälle 6600 bis 6609, 6773 bis 6775), und zwar so, wie der Code dahinter es kennt.
* **`trust x`** prüft seit 29.12.2026 selbst und wirft bei `undefined` (SPEC 8.10b, Fälle 6545 und 6962). Darum ist jedes `defined` der Tabelle ein Beweis; vorher galt es bei einem `trust` eines Texts oder Objekts im
  ganzen Programm nicht.

**Libraries und Programme mit Plugins** haben ihre Tabelle seit 29.12.2026 auch (vorher nicht, weil das Programm ein `resume` haben kann): Fall `linkage/typed-fields`.

**Felder ohne ihre Hilfsfunktion** (`DirectFieldIndex`, `DirectSetField`): kennt der Generator die Klasse, liest und schreibt er das Feld an seiner Stelle, seit 29.12.2026 auch in einer Library, mit
Threads (also in jedem Programm mit ui) und wenn eine andere Klasse eine Property desselben Namens hat. Die Stelle gilt für jede abgeleitete Klasse, auch in einem anderen Modul. Ein Text oder ein Lambda
geht dabei durch `fieldTaken` (ein Thread, der es aus den Globalen liest, zählt es für sich). Geschrieben wird mit Threads und in einer Library nur eine Zahl oder ein `bool` direkt, deren Typ
bewiesen ist: ein fire-Thread und ein Objekt mit einer `probe` brauchen dort trotzdem die Hilfsfunktion, und beide Wege samt Prüfung machten eine Einheit von ui um 2 % größer statt kleiner und
ihr Übersetzen um 17 % langsamer.

Gemessen am 29.12.2026 an der Einheit `UI_Separator` von ui (`--linkage shared`, gcc -O2): Maschinencode 2,07 -> 1,70 MB (**-18 %**), Übersetzen 60 -> 45 s (**-25 %**), Feldzugriffe über den Namen in
ganz ui 12.173 -> etwa 5.600.

**Der Prüfstand.** `FIRE_TYPE_ASSERT=1 forge build x.fire --engine native` schreibt an jede Adresse mit einem Eintrag dessen Prüfung in das C, auch wo der Generator den Typ selbst kannte. Ein Wert, der
nicht passt, beendet das Programm: `FIRE_TYPE_ASSERT: 'M.F', address 235: the type is defined I, the value Int (0 0 64)` (Funktion, Adresse im Bytecode, Eintrag, Art und in Klammern
Einheit, `reserved`, Breite). Nur für die Tests von forge; so läuft die ganze Gruppe:

```
FIRE_TYPE_ASSERT=1 forge conformance native --engine native --toolchain tcc -j 2
```

**Dabei gefunden und behoben**: eine Library verglich zwei Objekte ihrer Klasse als Referenzen, auch wenn eine davon abgeleitete Klasse des Programms ein eigenes `operator==` hat
(`linkage/typed-values`). Eine Klasse, die eine Library oder ein Programm mit Plugins kennt, gilt dort jetzt als eine, die überladen sein kann.

### Gemessen

callgrind, RELEASE, gcc 13 -O2, x86-64, Millionen Instruktionen, vor und nach Paket B auf demselben Stand (Paket A ist nicht dabei). Die Programme der [Nachmessung](#was-die-schritte-bringen) gab es nicht mehr;
diese sind nach ihrer Beschreibung neu geschrieben, die Zahlen sind darum nicht mit der Tabelle dort vergleichbar, nur die Prozente ungefähr.

| Programm | vorher | nachher | | Text in Bytes |
|---|---|---|---|---|
| Suchbaum | 80,6 | 77,5 | -4 % | 90773 -> 91219 |
| n-Körper, `List<Body>` | 18,1 | 12,8 | **-29 %** | 215786 -> 214498 |
| n-Körper, `Body[]` | 9,7 | 9,7 | 0 % | 157931 -> 155547 |
| Interface-Aufrufe | 19,4 | 16,8 | **-13 %** | 197481 -> 197213 |
| Bestellungen (`List`, `Dictionary`, Lambdas) | 98,1 | 92,5 | -6 % | 398489 -> 394054 |
| Lexer | 112,4 | 61,3 | **-45 %** | 105053 -> 101749 |
| linq | 458,4 | 445,7 | -3 % | 468366 -> 406468 |
| spark: Textvergleich | 232,9 | 203,2 | **-13 %** | 297218 -> 297754 |
| spark: `OvDef.Scan` | 158,2 | 37,1 | **-77 %** | 208901 -> 205189 |
| regex | 720,3 | 574,9 | **-20 %** | 686073 -> 666845 |
| markdown | 223,9 | 193,2 | **-14 %** | 1227735 -> 1178556 |
| ui: Knoten ohne Fenster (Fall 3212) | 3,9 | 3,7 | -4 % | 7936808 -> 7810352 |
| ui: `TextArea` (Fall 3210) | 39,6 | 37,8 | -5 % | 11547016 -> 11213080 |
| `string` | 26,2 | 24,3 | -7 % | 78219 -> 76279 |
| `listparam` | 69,4 | 69,0 | -1 % | 176237 -> 176309 |
| json, `list`, `method`, `alloc`, `lambda`, `fib` | | | 0 % | höchstens +16 Bytes |

* Von `OvDef.Scan` und dem Lexer kommt der größere Teil aus `s[i]` und `s.Length` an der Stelle: mit der Tabelle und dem Vergleich allein waren es -42 % und -36 %.
* Der Prototyp, auf dieselben Programme angewandt, kommt bei n-Körper, Interface-Aufrufen, `OvDef.Scan` und regex auf dieselben Zahlen wie die Tabelle hier.
* Bei `Body[]` weiß der Generator die Klasse schon vom Feld. Was bleibt, ist „lebt noch“.

## Nachmessung vom 26. Dezember 2026

Frage des Besitzers: welche Prüfungen zur Laufzeit lassen sich sparen, wenn der Compiler die Typen weitergibt? Der Prototyp vom 25. Dezember wurde dafür auf den Stand mit den neuen
Regeln gebracht (geprüftes Rechnen, `defined`-Felder, `any` in Parameter ist ein Fehler, Einheiten in Lambdatypen, Casts in generischem Code) und erweitert: `string`, `char`,
Enum in der Tabelle, Typargumente einer `List`, dazu zwei Änderungen an der Laufzeit. callgrind und cachegrind, Millionen Instruktionen, RELEASE, gcc -O2; alle Ausgaben wie ohne die
Änderung.

### Wohin die Instruktionen gehen

Anteil in Prozent, heutiger Stand, je Zeile des C und der Laufzeit zugeordnet. Eine Zeile zählt zu genau einer Spalte, die Grenzen sind darum ungefähr.

| Programm | lebt noch | Besitz | Zähler | Klasse, Art | Typargumente | Vergleich, `truthy` ohne Art | Array ohne Art | Trace, Stack | Ausnahme-prüfung | Aufruf |
|---|---|---|---|---|---|---|---|---|---|---|
| Suchbaum | 5 | 17 | 2 | 7 | 0 | 5 | 0 | 14 | 0 | 43 |
| n-Körper | 11 | 19 | 3 | 2 | 0 | 12 | 7 | 6 | 0 | 18 |
| Interface-Aufrufe | 6 | 26 | 3 | 6 | 8 | 13 | 7 | 4 | 0 | 8 |
| Bestellungen (`List`, `Dictionary`, Lambdas) | 5 | 27 | 7 | 5 | 5 | 10 | 8 | 3 | 3 | 8 |
| Lexer | 3 | 22 | 7 | 2 | 3 | 16 | 9 | 3 | 3 | 11 |
| linq | 3 | 26 | 3 | 2 | 2 | 25 | 4 | 2 | 5 | 7 |
| spark: Textvergleich | 1 | 3 | 2 | 1 | 1 | 21 | 37 | 1 | 0 | 3 |
| spark: `OvDef.Scan` | 1 | 16 | 4 | 1 | 2 | 22 | 15 | 2 | 3 | 7 |
| regex | 3 | 14 | 1 | 7 | 3 | 19 | 17 | 2 | 3 | 11 |
| markdown | 3 | 22 | 4 | 2 | 3 | 12 | 9 | 2 | 3 | 9 |
| ui | 11 | 17 | 2 | 4 | 0 | 9 | 0 | 2 | 2 | 13 |

* `json` fehlt: 94 % sind die Laufzeit selbst (Text lesen, Felder suchen), dort hilft kein Typ.
* Zugriffsrechte (`private`) fragt nur der Zugriff über den Namen. Die Frage nach der Einheit steckt in den Prüfungen der Art; die Programme rechnen ohne Einheit.
* Die Grenzen eines Arrays stehen im selben Test wie Art und Leben des Arrays, in der Spalte „Array“ und im Code selbst. Kein Typ beweist einen Index: sie bleiben.
* „Trace, Stack“ enthält das Merken der Zeile (`TF.line`).

### Was die Schritte bringen

Jede Spalte enthält die links davon. **Laufzeit**: Paket A. **Tabelle**: `int`, `float`, `bool`, `word`, Klasse. **dazu Text**: `string`, `char`, Enum. **Ohne Wächter**: alle
Klassen- und Zahlenprüfungen an Parametern und Variablen weggelassen, auch die nötigen - die Obergrenze für den zweiten Eingang.

| Programm | heute | Laufzeit | Tabelle | dazu Text | Ohne Wächter |
|---|---|---|---|---|---|
| Suchbaum | 100,8 | 94,1 (-7 %) | 92,2 (-9 %) | 92,2 (-9 %) | 71,3 (-29 %) |
| n-Körper | 28,8 | 26,4 (-8 %) | 20,3 (-30 %) | 20,3 (-30 %) | 20,1 (-30 %) |
| Interface-Aufrufe | 28,8 | 24,6 (-14 %) | 15,8 (-45 %) | 14,1 (-51 %) | 13,8 (-52 %) |
| Bestellungen (`List`, `Dictionary`, Lambdas) | 85,1 | 77,7 (-9 %) | 74,1 (-13 %) | 68,8 (-19 %) | 63,1 (-26 %) |
| Lexer | 95,2 | 92,5 (-3 %) | 88,5 (-7 %) | 75,7 (-20 %) | 71,5 (-25 %) |
| linq | 66,7 | 63,9 (-4 %) | 58,9 (-12 %) | 58,5 (-12 %) | 56,1 (-16 %) |
| spark: Textvergleich | 49,8 | 33,4 (-33 %) | 30,3 (-39 %) | 30,1 (-40 %) | 27,9 (-44 %) |
| spark: `OvDef.Scan` | 76,8 | 73,3 (-5 %) | 66,5 (-13 %) | 54,0 (-30 %) | 53,0 (-31 %) |
| regex | 514,3 | 505,1 (-2 %) | 406,9 (-21 %) | 406,8 (-21 %) | 387,1 (-25 %) |
| markdown | 170,0 | 161,3 (-5 %) | 150,5 (-11 %) | 147,1 (-13 %) | 142,5 (-16 %) |
| ui | 431,4 | 389,5 (-10 %) | - | 363,5 (-16 %) | - |
| json | 111,9 | 111,9 (0 %) | 111,7 (0 %) | 111,7 (0 %) | 111,8 (0 %) |
| `listparam` | 37,2 | 37,1 (0 %) | 36,9 (-1 %) | 36,6 (-2 %) | 33,0 (-11 %) |
| `string` | 75,9 | 75,6 (0 %) | 59,8 (-21 %) | 59,8 (-21 %) | 59,9 (-21 %) |
| `list` | 34,6 | 34,6 (0 %) | 34,6 (0 %) | 34,6 (0 %) | 34,2 (-1 %) |
| `alloc` | 41,0 | 41,5 (+1 %) | 42,1 (+3 %) | 41,4 (+1 %) | 41,4 (+1 %) |
| `method` | 13,4 | 13,4 (0 %) | 13,4 (0 %) | 13,4 (0 %) | 13,4 (0 %) |
| `lambda` | 3,3 | 3,3 (0 %) | 3,3 (0 %) | 3,3 (0 %) | 3,3 (0 %) |
| `fib` | 5,0 | 5,1 (0 %) | 5,1 (0 %) | 5,1 (0 %) | 5,1 (0 %) |

Größe des Programms (Text, Bytes), heute -> Laufzeit -> alle Einträge -> ohne Wächter: regex 685416 -> 689273 -> 661152 -> 619973; markdown 1228606 -> 1242369 -> 1184309 -> 1115058;
ui, mit Laufzeit -> mit Tabelle: 5415638 -> 5280406.

**Der Rest danach.** Je eine Sache aus dem C genommen, bezogen auf die Spalte „dazu Text“. Nur zum Messen: diese Programme sind nicht mehr sicher.

| Programm | alle Handle-Prüfungen (`FIRE_UNCHECKED`) | `self` lebt am Eingang, Blattfunktionen ohne Trace und Stack-Prüfung | „lebt noch“ einmal je Variable in geradem Code | Trace-Frames | Ausnahmeprüfung hinter Aufrufen | Besitzlisten, in die nichts kommt |
|---|---|---|---|---|---|---|
| Suchbaum | -21 % | 0 % | 0 % | -9 % | 0 % | -1 % |
| n-Körper | -37 % | **-21 %** | 0 % | -11 % | 0 % | -1 % |
| Interface-Aufrufe | -17 % | -2 % | 0 % | -2 % | 0 % | -2 % |
| Bestellungen | -18 % | -2 % | -1 % | -2 % | -5 % | -1 % |
| Lexer | -14 % | -2 % | 0 % | -3 % | -1 % | -1 % |
| linq | -11 % | 0 % | 0 % | -1 % | -7 % | -4 % |
| spark: Textvergleich | -16 % | -7 % | 0 % | 0 % | 0 % | -7 % |
| regex | -15 % | -2 % | 0 % | -3 % | -1 % | 0 % |
| markdown | -11 % | -2 % | 0 % | -2 % | -2 % | -1 % |
| `method` | -22 % | **-37 %** | 0 % | -15 % | -22 % | 0 % |
| `alloc` | -14 % | -1 % | 0 % | 0 % | -18 % | -1 % |
| `fib` | 0 % | 0 % | 0 % | 0 % | -40 % | 0 % |

* „Lebt noch“ einmal je Variable bringt nichts, solange jeder Aufruf dazwischen die Gewissheit nimmt: das alte Ziel „9 bis 28 %“ braucht eine Analyse über Funktionen hinweg.
* Die Ausnahmeprüfung in `fib` ist nötig: der Aufruf kann den Stack überlaufen lassen, und das ist eine Ausnahme.
* Die Zahlen lassen sich nicht addieren.

**Ein Aufruf im Einzelnen**: `FindIn` und `Sum` des Suchbaums von Hand geändert, ausgehend von 92,2 (alle Einträge):

| Änderung | M Instruktionen |
|---|---|
| keine Besitzliste, kein Zähler für einen Klassen-Parameter (die Funktion besitzt nichts) | 86,2 |
| dazu keine Prüfung der Parameter am Eingang (zweiter Eingang) | 67,9 |
| dazu „lebt noch“ einmal je Parameter und keine Frage nach der Art, die feststeht (in `Sum` auch über einen Aufruf hinweg: nur eine Obergrenze) | 55,4 |
| dazu kein Trace-Frame | 44,6 |

Der Klassen-Parameter ist als `Value` schon in zwei Registern; ein Zeiger statt des `Value` spart darum wenig.

### Stimmen die Voraussetzungen jetzt?

Prüfstand: der Prototyp schreibt an jede Stelle der Tabelle die Prüfung ihres Eintrags in das C. 978 der 986 Fälle aus `tests/cases/native` (RELEASE, TinyCC, die geänderte Laufzeit aus
Paket A), die übrigen 8 lassen sich hier nicht übersetzen (bei 5 ist das der Fall selbst): **keine Meldung**, und die Ausgaben sind so wie ohne die Tabelle. Einer (5903) bricht
manchmal ab, aber auch ohne Tabelle und mit der heutigen Laufzeit (6 von 90 Läufen, zwei nebeneinander: `realloc(): invalid old size`): zwei Threads geben zugleich Pinsel frei, und `fire_gfxb_unpush`
(`packages/graphics/native/fire_bridge_graphics.h`) hatte keine Sperre für ihre gemeinsame Liste (mit ASan gesehen). Das hatte nichts mit den Typen zu tun: der Generator ließ bei den Funktionen von graphics die Sperre des Pakets weg (**behoben**, 26.12.2026, `native/6527`).

| Schritt | Voraussetzung | Gilt sie? |
|---|---|---|
| Typ überlebt seine Prüfung | die Prüfung steht davor | ja |
| Eintrag für `int`, `float`, `bool`, `word` ohne Einheit | der Wert passt nach den Prüfungen des Ausdrucks | ja; `&&`, `\|\|` und `word ^` dürfen seit dem 26.12.2026 einen Eintrag haben. ein Element (`a[i]`) als `defined` weiter nicht |
| Eintrag für `string`, `char`, Enum | ebenso; ein Enum trägt seine Nummer | ja, keine Meldung |
| Eintrag für eine Klasse | die Klasse stimmt, das Leben nicht | ja |
| Typargument einer `List` | die Typargumente sind invariant und werden an jeder Zuweisung geprüft | ja: `List<defined int>`, `List<int : any>`, `List<any>` als `List<int>` werfen (VM und nativ) |
| Eintrag für ein Array | der Wert ist ein Array dieses Typs | **nein**: 27 Fälle melden ([unten](#verbliebene-lücken)) |
| Zweiter Eingang | der Aufrufer hat jeden Parameter bewiesen | nur wo jedes Argument einen Eintrag hat; Elemente und `any` nehmen den geprüften |
| Schmale Zahlen (`int[8]`, `byte`, `float[32]`) | der Wert passt in die Breite | **nein** ([unten](#verbliebene-lücken)); sie bekommen auch keinen Eintrag |

### Was der Prototyp falsch machte

Drei Fehler, jeder erst durch die Fälle gefunden. Sie sind die Regeln für den Einbau:

1. **„Eine Liste von genau diesem Typ“ ist nicht „eine Liste, die diese Funktion gemacht hat“.** `ExactObjType` steht heute für beides. Als der Typ aus der Tabelle kam, ließ
   `foreach` den Weg über den Enumerator weg, und mit Threads brach es ab (2310, 4392, 6112: `Method 'GetEnumerator' not found on 'List'`). Getrennt sind die Fälle richtig.
2. **Ein Slot mit einer Klasse braucht mit Threads doch seine Buchführung.** Die Regel „eine Klasse wird nie gezählt“ (`refs` löschen) ließ 1510 und 1800 mit
   `DestroyedException` enden. Der Gewinn war 0 bis 2 %: weglassen.
3. **Der Text eines Typarguments muss den Durchgang überleben** (`FG_PERM`): sonst stürzt der Generator bei großen Programmen ab.

### Verbliebene Lücken

VM und nativ verhalten sich in den Programmen gleich; keines las falschen Speicher.

| Lücke | Kleinstes Programm | Was passiert |
|---|---|---|
| `ref int` nimmt eine schmale Variable (**geschlossen**, 26.12.2026) | `class U { public static undefined Inc(ref int x) { x = 1000 } }` `int[8] v = 1` `U.Inc(v)` `print(v)` | jetzt `TC002` in beide Richtungen; über `any` eine `ArgumentException` am Anfang der Methode (`types/6528`, `native/6529`) |
| Speichern einer zu breiten Zahl mit `Reflect.Set` (**geschlossen**, 26.12.2026) | `Reflect.Set(w, "a", 300)` für `public int[8] a` | jetzt eine `OverflowException`, auch über `any`, wenn zwei Klassen ein Feld gleichen Namens mit verschiedener Breite haben (`native/6525`, `6526`) |
| Speichern einer zu breiten Zahl in ein Feld, dessen Name in einer anderen Klasse einen anderen Typ hat, oder durch ein `any` (**geschlossen**, 27.12.2026) | `class H { public P p }`, `class A { public int[8] p }`, `a.p = big` | jetzt eine `OverflowException`, auch nativ: der direkte Speicherbefehl prüft die Breite des einen Feldes, wo davor kein passendes `ConvertWidth` steht (`OpenWidth` in `gen/cppgenerator4.c`; `native/6621` bis `6623`) |
| Ein Parameter mit Breite, dem ein `any` gegeben wird (**geschlossen**, 27.12.2026) | `F(byte v)` mit `'Ł'`, `F(float[16] v)` mit `70000`, `F(int[8]:cm v)` mit `2m` | der Parameter hielt 321, 70000 und 200cm; jetzt eine `OverflowException`. `defined byte` und `defined word` prüfen nativ in derselben Reihenfolge wie die VM: erst alle Breiten, dann die Einheiten, dann die Arten (`paramWidth`, `gen/cabi.c`; `native/6627`, `native/6628`) |
| Ein Zeichen in einem Feld `int:cm` (**geschlossen**, 27.12.2026) | `a.f = x` mit `any x = 'a'` | das Feld hielt 97 ohne Einheit; jetzt die `UnitMismatchException` wie bei einer Variablen (`adaptUnit`; `native/6626`) |
| `?:` mit zwei Einheiten, die nicht passen (**geschlossen**, 26.12.2026) | `var q = c ? 5m : 3s` | jetzt `TC006` (`types/6522`) |
| Der statische Typ `int[]` und der Wert | `var r = 1..3`, ein Literal vor seiner Prüfung | der Wert ist noch ein Array ohne Elementtyp. Folgenlos, solange kein Eintrag daraus wird; mit Einträgen änderte sich die Ausgabe von 0880 und 5680 |
| `trust u` ([Frage 4](#offene-fragen)) | `M.Twice(trust u)` | war `undefined`, obwohl der Typ `defined int` sagt; seit 29.12.2026 wirft das `trust` |
| `e.resume()` | `(a[9] == 2)` | der Wert war `undefined`, der Typ sagt `int` (**erledigt**: seit 28.12.2026 wird die ganze Anweisung verlassen) |
| Die Breite einer Rechnung im 32-Bit-Programm | `int[64] big = 3000000000` `(n ? big : i) * 2` | der Typ ist `int`, der Wert ein `int[64]`: dort haben Zahlen keinen Eintrag |

Gesucht und **dicht** gefunden (je ein Programm, VM und nativ): Speichern falscher Klassen, Texte, Enums und Einheiten in Felder und Elemente über `any`; Zeiger; Lambdas aus `any`; Methoden
eines Interfaces über `any`; `ref` aus generischen Methoden; `defined`-Felder in einer virtuellen Methode aus dem Konstruktor; Verengung durch `!= undefined` und `is of` mit einem
Aufruf dazwischen; `Dictionary` und `List` über `any`; zerstörte Objekte hinter einer Methodenreferenz.

### Rangliste

Gewinn der Instruktionen, von links nach rechts gestaffelt wie oben (jeder Punkt bezogen auf den Stand davor). **Sicher**: das Verhalten bleibt beweisbar gleich, oder eine Prüfung über alle
Fälle deckt es. **Unsicher**: zuerst in einen Versuchs-Branch.

| # | Kandidat | Was weiß wer, wo geht es verloren | Gewinn nativ | Größe | Risiko | Aufwand | |
|---|---|---|---|---|---|---|---|
| 1 | `new int[n]` für ein `defined int[]` füllt jedes Element einzeln über `Value` (`arrMakeDefined`) | der Generator kennt das Ziel; er ruft `newTypedArray` ohne `defined` und danach `typeArrayAt` | Textvergleich **-33 %**, sonst 0 | 0 | keins: eine Schleife über Zahlen statt über `Value` | sehr klein | **gebaut** (A) |
| 2 | Besitz: zuerst fragen, ob die Liste etwas hält (`claimToListP`, `hoistFromP`, `claimToHolder`, `transferTreeP`, `finishArgs`) | kein Typ | **-2 bis -14 %**, ui **-10 %** | +1 bis +2 % | keins: was eine Liste besitzt, steht in ihr | sehr klein | **gebaut** (A) |
| 3 | Seitentabelle mit `int`, `float`, `bool`, `word`, Klasse; der Typ überlebt seine Prüfung | `fcNoteExprType` weiß es, `FcResolveResult` und `FcChunk` haben kein Feld dafür | Interface **-36 %**, n-Körper **-23 %**, `string` **-21 %**, regex **-19 %**, sonst -2 bis -9 %; json, Schleifen 0 | +1 bis -4 % | ein falscher Eintrag liest falschen Speicher: nur mit dem Prüfstand | klein | **gebaut** |
| 4 | Dazu `string`, `char`, Enum und der Vergleich zweier Objekte | der Generator hat keine Art für sie; eine Klasse mit eigenem `operator==` im Programm macht jeden unbekannten Vergleich zum Aufruf | `OvDef.Scan` **-19 %**, Lexer **-14 %**, Interface -11 %, Bestellungen -7 %, sonst 0 bis -2 % | 0 bis -3 % | wie 3 | klein | **gebaut** |
| 5 | `foreach` über eine Liste, deren Typ nur die Prüfung kennt (Parameter, Feld), zählt ohne Enumerator | Typargument und Klasse stehen am Ausdruck | `listparam` **-39 %**, Interface -12 %, Bestellungen -2 bis -4 % | 0 | mit Threads falsch (drei Fälle), Leben der Liste | mittel | **gebaut** (G), ohne Threads |
| 6 | Zweiter, ungeprüfter Eingang | nach 3 kennt der Aufrufer seine Argumente | höchstens Suchbaum **-23 %**, `listparam` -10 %, Bestellungen -8 %, Textvergleich -7 %, Lexer -6 %, regex -5 %, ui -4 % | höchstens -2 bis -8 %, dazu die zweiten Eingänge | jeder Weg, der nicht bewiesen ist, muss den geprüften nehmen | mittel | **nicht machen**: nach F und G höchstens -1 bis -5 % (E) |
| 7 | `self` lebt am Eingang (jeder Aufrufer hat gefragt); eine Funktion, die dann nichts ruft und nichts wirft, braucht keinen Trace-Frame, keine Stack-Prüfung, und ihr Aufruf keine Ausnahmeprüfung | kein Typ; `TraceCannotThrow` ist schon da und scheitert an der Frage nach `self` | `method` **-37 %**, n-Körper **-21 %**, Textvergleich -7 %, sonst 0 bis -2 % | kleiner | alle Eingänge durchsehen: Destruktor, Lambda mit `on`, Reflection, Threads (ein anderer zerstört das Objekt) | mittel | **gebaut** (F), ohne Threads und anders: die Frage nach `self` bleibt |
| 8 | regex mit `int[]` statt `any` in `Run` und `RegexMatch.Caps` | die Quelle verschweigt es | regex **-11 %** (nach 3; ohne 3 -7 %) | 0 | `RegexMatch.Caps` ist öffentlich: sein Typ wird enger | sehr klein | **gebaut** (D) |
| 9 | Keine Besitzliste, kein Zähler in Funktionen, die nichts besitzen | der Generator, wenn er seinen eigenen Durchgang danach fragt | Suchbaum -7 % (von Hand), linq -4 %, Textvergleich -7 %, sonst 0 bis -2 % | kleiner | eine Liste zu wenig: Leck oder ein Objekt, das zu früh weg ist | mittel | **zurückgestellt**: nur der Suchbaum gewinnt (E) |
| 10 | „Lebt noch“ über Aufrufe hinweg | niemand; braucht „diese Funktion zerstört nichts“ | höchstens 10 bis 37 %, mit allen anderen Handle-Prüfungen zusammen; in geradem Code 0 | kleiner | ein Fehler liest freien Speicher | groß | **unsicher**, zuletzt |
| - | Tests der Typargumente (`targOf_… == &ta_…`) an eigenen Listen | nach 5 | nur Anteil bekannt: 2 bis 6 % nach 4 | kleiner | wie 5 | klein | mit 5 |
| - | Einträge für Arrays | - | 0 in allen fünf gemessenen Programmen | 0 | falsch (oben) | - | nicht machen |

Was für alle Einträge gilt:

* **Module und Plugins**: eine Library benutzt die Tabelle nicht ([warum](#was-gebaut-ist-paket-b)). Was eine Library ausführt, bleibt der geprüfte Eingang; der ungeprüfte ist `static` in
  seiner C-Datei. Ein Ergebnis aus einer Library, die getrennt oder mit einem älteren forge gebaut ist, bekommt keinen Eintrag, außer sie prüft es selbst am Rücksprung.
* **VM und nativ**: die Tabelle ändert nur C. Ausnahme, Ort und Trace bleiben gleich, weil keine Prüfung wegfällt, die noch etwas finden kann.
* **Schmale Ziele**: ein Programm mit schmaleren Zahlen als 64 Bit hat keine Einträge für `int` und `float` ([oben](#was-gebaut-ist-paket-b)). Mit dem Prüfstand liefen dort 250 Fälle mit
  `-i 32` und 126 mit `-i 16` (TinyCC), mit derselben Ausgabe wie vorher bis auf drei, deren Ausgabe auch vorher von Lauf zu Lauf wechselt; alle Fälle nicht.

### Pakete

Vier Pakete ohne gemeinsame Datei, die nebeneinander laufen können, danach drei, die Dateien von B ändern oder seine Einträge brauchen:

| Paket | Inhalt | Dateien | |
|---|---|---|---|
| **A: Laufzeit** | 1 und 2 | `native/runtime/fire_rt.h` | **gebaut** |
| **B: Tabelle** (**gebaut**, [oben](#was-gebaut-ist-paket-b)) | 3 und 4; Prüfstand `FIRE_TYPE_ASSERT` | `native/forge/typechecker4.c`, `resolver.c`, `bytecode.c`, `compiler.c`, `compiler2.c`, `project/linkplan.c`, `gen/cppgenerator.c`, `gen/cppgenerator3.c`, `gen/cppgenerator6.c`, `gen/cppgenerator7.c`, `gen/cppgenerator8.c`, `gen/native.c`; keine neue Hilfe in der Laufzeit | sicher |
| **C: VM** | Zwischenspeicher für fehlende Operatoren und für bestandene Klassenprüfungen ([unten](#die-vm)), das Speichern in Felder, `float` | `native/vm/vm_run.c`, `vm.h`, `vm_plugin.c` | **gebaut** |
| **D: regex** | 8 | `packages/regex/regex.fire` | **gebaut** |
| **E: Eingänge** (nach B) | 6 und 9 | `gen/cabi.c`, `gen/cppgenerator2.c` (Wächter am Eingang), `gen/cppgenerator5.c` (Rückgabe), `gen/cppgenerator7.c` (Aufrufe) | nicht gebaut: der Gewinn trägt das Risiko nicht |
| **F: Blattfunktionen** (nach B, neben E) | 7 | `gen/trace.c`, `gen/cppgenerator3.c` (Kopf der Funktion), `fire_rt.h` (`FIRE_TF_RARE`) | **gebaut** |
| **G: `foreach`** (nach B) | 5 | `gen/cppgenerator8.c`, `gen/cppgenerator2.c` (Hilfen), `gen/cppgenerator5.c`, `fire_rt.h` | **gebaut** |

Ein Fall in den Suiten zu jedem Fehler aus dem Abschnitt [oben](#was-der-prototyp-falsch-machte) gehört zu B und G. Punkt 10 erst, wenn jemand beweisen kann, dass eine Funktion nichts zerstört.

### Gebaut und gemessen

callgrind, Millionen Instruktionen, gcc -O2, dasselbe erzeugte C mit der Laufzeit vorher und nachher; die Ausgaben sind gleich. Die Programme sind eigene, nicht die der Tabellen oben.

**A (Laufzeit).** `arrPackedZeroUndef` geht je Elementart roh über die Elemente. Die Hilfen für den Besitz fragen an der Aufrufstelle, ob die Liste etwas hält, und rufen erst dann
(`finishArgsSlow`, `claimToHolderSlow`, ...); der Zeiger auf die Argumentliste wird auch ohne Inhalt gelöscht.

| Programm | vorher | nachher | | Text |
|---|---|---|---|---|
| Suchbaum | 70,9 | 64,0 | **-10 %** | 0 % |
| n-Körper | 18,4 | 17,8 | -3 % | +0,8 % |
| Interface-Aufrufe | 5,73 | 5,39 | -6 % | 0 % |
| Bestellungen | 13,0 | 11,7 | **-10 %** | +1,4 % |
| Textvergleich, nur `defined int[]` | 358,1 | 88,2 | **-75 %** | +0,3 % |
| spark: Textvergleich | 31,6 | 18,3 | **-42 %** | -0,7 % |
| regex | 376,4 | 362,8 | -4 % | +1,9 % |
| markdown | 40,4 | 38,0 | -6 % | +1,9 % |
| ui | 569,9 | 528,2 | **-7 %** | +0,8 % |
| json, `list`, `string`, `method`, `lambda` | | | 0 % | 0 bis +1,1 % |
| `alloc` | 80,8 | 83,0 | +3 % | -0,4 % |

`alloc` verliert, weil dort fast jede Liste etwas hält: die Frage kommt dazu.

**C (VM).** Wie es geht, steht in [VM_C.md](VM_C.md#was-sich-die-vm-merkt). Anders als im Prototyp merkt sich nicht die Stelle im Code eine Klasse, sondern der erklärte Typ alle, die
schon passten: darum kostet eine Stelle, an der die Klasse wechselt, nichts mehr, sie gewinnt. Dazu kam das Speichern in ein Feld mit erklärtem Typ, das bisher jedes Mal ganz neu
suchte. Instruktionen der VM (-O2), dieselbe Programmdatei:

| Programm | vorher | nachher | |
|---|---|---|---|
| Suchbaum | 1116,7 | 974,7 | **-13 %** |
| n-Körper | 302,6 | 266,0 | **-12 %** |
| Interface-Aufrufe | 186,2 | 127,3 | **-32 %** |
| Bestellungen | 102,7 | 103,2 | +1 % |
| Textvergleich, nur `defined int[]` | 842,3 | 598,3 | **-29 %** (mit A: die VM benutzt dieselbe Laufzeit) |
| spark: Textvergleich | 273,4 | 249,7 | -9 % |
| `method` | 1909,7 | 1693,7 | **-11 %** |
| `float` | 304,9 | 278,2 | -9 % |
| `alloc` | 747,4 | 713,8 | -4 % |
| markdown | 380,1 | 358,4 | -6 % |
| `array`, regex | | | -3 %, -2 % |
| json, `list`, `lambda`, `loop`, `fib` | | | -0,3 bis +0,6 % |
| Schleife mit acht Feldern verschiedener Art (`int`, `byte`, `int[16]`, `float`, `float : m`, `defined int`, `string`, `any`) | 832,2 | 653,6 | **-21 %** |
| Schleife mit einem Feld: `int` / `defined int` / `byte` / `float` / Klasse | 91,2 / 94,5 / 102,3 / 91,3 / 104,4 | 82,8 / 82,8 / 92,4 / 80,4 / 82,2 | -9 / -12 / -10 / -12 / **-21 %** |

Das Programm `fire` wächst um 0,4 % (Text). `linkage/plugin-operators` und `native/6546` prüfen Stellen, an denen die Klasse wechselt, einen Operator unter einer Klasse ohne ihn, ein
geladenes, losgelassenes und wieder geladenes Plugin und zwei Programme in einem Prozess.

**D (regex).** `RegexMatch.Caps` ist `int Caps[]`, `Run` nimmt `int caps[], int marks[], int steps[]`. Das Beispiel mit vier Mustern: nativ 365,2 -> 344,0 (**-6 %**, ohne die Seitentabelle; Text
+0,5 %), in der VM 0 %. Als `defined int[]` wären es 338,0 (-7 %); ein `int[]` des Programms bekäme davon aber eine Kopie statt des Arrays, darum ist
das öffentliche Feld ein gewöhnliches. `Caps` benutzt außerhalb von `regex.fire` niemand (Packages, Tools, Beispiele, Dokumente, Tests).

**G (`foreach`).** Eine Schleife über eine `List`, deren Klasse der Generator kennt (Parameter, Feld, Ergebnis eines Aufrufs), fragt einmal nach der Zahl der Elemente und liest vor jedem Element
das Array der Liste neu, wie schon bei einer Liste, die die Funktion selbst gemacht hat. Eine fehlende oder zerstörte Liste ist dieselbe Ausnahme wie vorher. Das Typargument wird
nicht geglaubt: `foreachInt` und `foreachReal` fragen das Array. Den Enumerator behalten: Programme mit Threads (und damit alle mit ui), Module, Debug-Builds und Programme mit einer Klasse, die
von `List` erbt und `GetEnumerator` oder `operator[]` selbst hat.

**F (kleine Funktionen).** Eine Funktion, deren C nur ruft, was nicht werfen kann, und auf seltenen Wegen Hilfen der Laufzeit, die es können (`add` hinter der Summe, die Ausnahme eines zerstörten
`this`, eine gescheiterte Parameterprüfung), hat am Eingang keinen Trace-Frame und keine Stack-Prüfung mehr. Beides steht dort, wo die Hilfe gerufen wird (`FIRE_TF_RARE`), mit der
Zeile der Stelle: der Trace ist gleich. Anders als im Prototyp bleibt die Frage, ob `this` lebt, in der Funktion; niemand muss sich auf die Aufrufer verlassen, darum
sind Destruktor, Lambda mit `on` und Reflection kein Sonderfall. Eine solche Funktion ruft keine andere Funktion des Programms: eine Rekursion ohne Stack-Prüfung gibt es nicht. Bis zum
30.12.2026 nicht in Programmen mit Threads, weil dort der Eingang eine Stelle ist, an der ein Thread anhalten kann ([dritter Teil](#programme-mit-threads-und-bibliotheken)).

Millionen Instruktionen, RELEASE, gcc -O2; die Zeilen sind eigene kleine Programme:

| Programm | vorher | mit G | mit G und F | | Text |
|---|---|---|---|---|---|
| `listparam` (mit dem Füllen der Liste) | 143,57 | 112,36 | | **-22 %** | -10 % |
| Interface-Aufrufe | 14,87 | 10,90 | 9,01 | **-39 %** | -11 % |
| `method` | 3,42 | 3,42 | 2,52 | **-26 %** | 0 % |
| Eigenschaften | 25,25 | 21,86 | 19,63 | **-22 %** | -11 % |
| n-Körper | 21,15 | 18,29 | 18,29 | **-14 %** | -11 % |
| Bestellungen | 33,91 | 31,67 | 31,13 | **-8 %** | 0 % |
| Lexer | 20,26 | 20,03 | 19,82 | -2 % | -7 % |
| regex | 112,33 | | 111,34 | -1 % | -1 % |
| Suchbaum | 42,40 | 42,40 | 42,40 | 0 % | 0 % |

**E (Eingänge), nicht gebaut.** Obergrenze nach F und G, von Hand im erzeugten C: **alle** Fragen nach `this` und alle Klassenprüfungen von Parametern gestrichen, auch die, die ein zweiter
Eingang behalten müsste: Suchbaum -3 %, Lexer -5 %, regex -4 %, n-Körper -3 %, Eigenschaften -0,5 %. Den großen Teil haben B, F und G schon geholt. Punkt 9 in `FindIn` und `Sum` des Suchbaums:
ohne Besitzliste -9 %, dazu ohne den Zähler des Parameters -11 %. Funktionen, die nur diese eine Liste haben, sind aber selten: 2 von 69 bei den Bestellungen, 2 von 22 im Lexer, 1 von 94
bei regex. Den Zähler wegzulassen hat im Prototyp Programme mit Threads abstürzen lassen (1510, 1800).

**Runde vom 29. Dezember 2026: weniger Code auf den seltenen Wegen, ein schnellerer Generator.** Gemessen an der größten Einheit der Bibliothek `ui`
(`UI.Separator`, Linux, gcc -O2, mit Threads und `resume`): der Maschinencode, und mit Callgrind die Programme in `tests/bench`.

| | vorher | nachher |
|---|---|---|
| Maschinencode der Einheit | 1715 KB | 1562 KB (-9 %) |
| Rechenzeit des Generators für `ui` (Stichproben, der Stand ohne das Überspringen zu dem mit allem) | 100 % | etwa 71 % |
| `tests/bench` (Instruktionen) | | `alloc` -0,9 %, `string` -0,5 %, die anderen gleich |

- **`defined`:** Weiß der Beweis der Typprüfung, dass ein Wert nie `undefined` ist, streicht der Generator `undefined` auch aus dem Typ, den er selbst
  gefunden hat. Eine Klasse oder ein Text, der bewiesen ist, wird am `return`, am Feld und bei `trust` nicht noch einmal geprüft; bei Objekten bleibt die Frage,
  ob sie leben. Am Eingang einer Funktion bleibt die Prüfung der Parameter: ein Aufrufer kann unbewiesen sein. `ui` hat fast keine `defined` Objekte, dort bringt es nichts.
- **Lebt das Objekt?** Generation und Markierung eines Slots liegen nebeneinander und werden mit einem Vergleich gelesen (`slotEntryPlain`). Was `leafAlive` eben
  gesehen hat, fragt der Feldzugriff dahinter nicht noch einmal (`objLive`): ein Thread gibt nur frei, was ihm gehört, und hält die Leseseite bis zum nächsten sicheren Punkt.
- **Seltene Wege als Aufruf:** die Fehlertexte von `truthy`, `!` und den Einheiten, der abgelaufene Zähler der sicheren Punkte, das Verlassen der Listen beim
  Abwickeln einer Ausnahme (`leaveCold`, `leaveBoth`) und die Einstiege nach einem `resume` (`resumedTo`). Damit hängt es nicht am Compiler, ob er sie einbettet.
- **`resume`:** Eine Anweisung, in der nichts werfen kann, bekommt keinen Einstieg mehr (2152 auf 1765 Sprungziele).
- **Generator:** Eine Funktion, seit deren Erzeugung sich nichts geändert hat, wird in der nächsten Runde nicht noch einmal erzeugt (`RoundChunk`). Dazu kommen
  Zahlen als Schlüssel und einfache Formate ohne `snprintf` und zwei gemerkte Antworten (`InstancesOf`, `NativesStandAlone`). Das erzeugte C ist Byte für Byte dasselbe.
- **Verworfen:** `adopt` und `claimToList` immer als Aufruf (kleiner, aber `alloc` +10 % und `string` +3 %). `this` nach einem `resume` als geprüft zu behandeln, brächte 0,35 % und wäre eine Frage an die Sprache.

**Zweiter Teil der Runde: Feldhelfer als Daten, direkte Wege in Modulen.** Gemessen an der ganzen Bibliothek `ui` (alle Einheiten, Linux, gcc -O2), die Laufzeit mit Callgrind an
kleinen Programmen aus Modulen (`FIRE_MODULES=1`).

| | vorher | nachher |
|---|---|---|
| Maschinencode der Helfer von `ui` | 5,3 MB | 2,4 MB |
| C von `ui` | 19,2 MB | 13,7 MB |
| Rechenzeit des Generators für `ui` | 33 s | 27 s |
| `list.Count` in einer Schleife (Instruktionen je Runde) | 887 | 43 |
| vier Felder von `this` setzen, zwei Aufrufe | 1584 | 1370 |
| drei Felder über `any` setzen, eines lesen | 444 | 603 |

- **Ein Getter und ein Setter für alle:** Je Feld entsteht eine Beschreibung statt eigener Funktionen ([NATIVE_BACKEND.md](NATIVE_BACKEND.md), „Feldhelfer eines Moduls“). Der Preis ist der
  Zugriff über `any`, der die Beschreibung lesen muss.
- **Direkt, wo die Klasse feststeht:** `fieldPut` setzt den Platz ohne den Helfer, wenn die Typprüfung den Wert bewiesen hat. Eine Eigenschaft, die nur eine Zahl zurückgibt, wird gelesen
  statt gerufen; vorher suchte ein fremdes Modul `Count` bei jedem Zugriff über den Namen.
- **Damals nicht gebaut, seit dem 2. Januar 2027 anders gelöst (unten):** Jedes Modul wurde beim ersten Bau zweimal erzeugt, einmal für seine eigenen Schalter und einmal mit denen aller
  Module. Die gemeinsamen zu raten, hätte mehr Schalter stehen lassen können als nötig, und der Schlüssel der Bibliothek hinge davon ab, was vorher gebaut wurde.

**Runde vom 2. Januar 2027: die Schalter vorab, jedes Modul einmal.** Gemessen an spark mit `--linkage shared --split on`, nur der Generator (`forge buildplan`, leerer Cache, gcc; die
Maschine war dabei von anderen belegt, die Zeiten schwanken um 10 %).

| | vorher | nachher |
|---|---|---|
| Durchgänge über alle 48 Module und das Programm | 2 | 1 |
| Linux: Zeit des Generators | 116 s | 78 s |
| Linux: Speicher (Spitze) | 3110 MB | 3084 MB |
| Ziel Windows (DLLs): Zeit des Generators | 109 s | 82 s |
| Ziel Windows: Speicher (Spitze) | 3197 MB | 3171 MB |
| darin: die Schalter vorab | – | 11 s (das Programm 7 s) |
| die 28 Beispiele unter `samples`, Rechenzeit zusammen | 135 s | 85 s |

- **Was gerechnet wird:** Die Schalter eines Programms aus Modulen sind die kleinste Menge, mit der kein Teil beim Erzeugen einen Schalter dazunimmt. Der Generator schaltet nur ein, nie aus.
  Darum führt jeder Anfang, der im Ergebnis liegt, zum selben Ergebnis: forge erzeugt alle Teile mit einer Menge, nimmt was herauskommt als nächste und hört auf, wenn nichts dazukam.
- **Der Anfang:** was die erste der vier bis fünf Runden des Generators je Teil von sich aus einschaltet, ohne den Text zusammenzusetzen (`fgFirstSwitches`, `FgGen.switchesOnly`). Für ein
  Modul ist das der Anfang genau des Laufs, der früher seine eigenen Schalter fand, also ein Teil davon. In spark und allen Beispielen war es schon alles.
- **Dasselbe C, dieselben Schlüssel:** Geschrieben wird wie vorher nur der letzte Durchgang, erzeugt mit der fertigen Menge. Verglichen mit dem Stand davor, Datei für Datei und der ganze
  Bauplan: spark für Linux und für Windows (343 Dateien der Bibliotheken, 196 des Programms), die 28 Beispiele mit `shared`, 135 Fälle aus `tests/cases/native` mit `static` und `--stripping 1`, 35 davon
  mit `shared` für Windows. Der Schlüssel einer Bibliothek hängt weiter nur von Quellen und Einstellungen ab. Unter dem Schlüssel ohne Schalter liegt statt einer Schnittstelle
  `<modul>.switches`.
- **Wo zwei Durchgänge bleiben:** wenn ein Schalter erst durch andere Teile entsteht. Von diesen 163 Programmen eines: JSON in eine Klasse des Programms mit `List<defined int>` (Fall 5707), dort
  schaltet erst der Bedarf von `json` im Programm die `defined`-Teile ein. Das kostet dann die Zeit von vorher und die Schalter vorab dazu.
- **`static` mit Stripping 2 und 3** (die Voreinstellung von `static`) begann schon mit den Schaltern eines Laufs über das ganze Programm. Dort gibt es einen zweiten Durchgang, wenn einem
  Modul etwas fehlt, das dieser Lauf nicht erreicht hat; das ist unverändert.
- **Nicht gebaut:** Die Runden des Generators selbst. Jede übersetzt jede Funktion neu, solange irgendwo etwas dazukam; in spark sind die Runden zwei bis fünf zwei Drittel der verbliebenen
  Zeit ([ROADMAP.md](../ROADMAP.md), „Der Bau von spark für Windows“).

#### Programme mit Threads und Bibliotheken

**Runde vom 30. Dezember 2026.** Ein Programm mit einem Thread (damit jedes mit ui) und jede Bibliothek nahmen bis dahin fast überall den allgemeinen Weg, auch wenn gerade kein Thread läuft.
Millionen Instruktionen (Callgrind, RELEASE, gcc -O2) der Programme aus `tests/bench`, einmal mit einem Thread, der nie startet, einmal mit einem, der läuft:

| Programm | ohne Thread | nie gestartet: vorher | nachher | gestartet: vorher | nachher |
|---|---|---|---|---|---|
| `array` | 20,8 | 100,4 | 42,4 (**-58 %**) | 133,4 | 53,9 (**-60 %**) |
| `list` | 7,4 | 20,1 | 11,7 (**-42 %**) | 34,5 | 34,0 (-2 %) |
| `method` | 2,2 | 31,0 | 18,4 (**-40 %**) | 53,7 | 38,5 (**-28 %**) |
| `shapes` | 2,1 | 5,7 | 4,9 (-14 %) | 8,9 | 8,3 (-7 %) |
| `words` | 23,8 | 33,0 | 30,1 (-9 %) | 41,1 | 37,7 (-8 %) |
| `tree` | 6,4 | 13,1 | 12,3 (-6 %) | 18,2 | 17,0 (-7 %) |
| `alloc`, `fib`, `lambda`, `string` | | | gleich | | gleich |

- **Methoden direkt rufen.** `DirectMethod` gilt auch mit Threads. Vor dem Aufruf steht nur die Frage, ob ein fire-Thread ein Objekt des Hauptprogramms benutzt (`xAwayTest`: erst `g_isThread`): dieser
  Aufruf geht weiter durch den Verteiler, der ihn dem Hauptprogramm gibt. Bei einer Methode, die nur liest (`readsOnly`), entfällt die Frage. Ein `actor` im Programm schaltet die direkten Aufrufe
  nur noch für seine eigene Klasse ab.
- **Kleine Funktionen ohne Haltestelle.** Eine Funktion ohne Schleife, die keine andere fire-Funktion ruft (F), hat auch mit Threads keinen Trace-Frame, keine Stack-Prüfung und keinen sicheren Punkt am
  Eingang mehr: der nächste liegt gleich dahinter.
- **Array-Elemente am Platz schreiben**, wenn das Array nicht den Globalen gehört oder das Hauptprogramm selbst schreibt (Flag 64 und `FIRE_DOM_THREAD`). Ein Thread, der in ein Array der Globalen
  schreibt, nimmt weiter den Helfer mit seinem Abschnitt.
- **Direkte Aufrufe in Bibliotheken und in Programmen mit `--linkage shared`** (`OpenCall`). Eine Methode kann dort später überschrieben werden, auch eine private. Darum fragt eine kleine Funktion je Ziel nach der
  Klasse: die Nummern der eigenen Klassen liegen nebeneinander, also reicht ein Vergleich; eine Klasse eines anderen Moduls (`List`) muss genau diese sein. Alles andere geht durch den Verteiler. In ui sind das
  714 Funktionen. Ein kleines Programm mit `--linkage shared` aus lauter Methodenaufrufen braucht 97,1 statt 139,7 Millionen Instruktionen (**-30 %**); der Maschinencode von ui wächst um 2 %, seine Übersetzungszeit nicht. Die Frage an
  jeder Aufrufstelle hätte ihn um 8 % vergrößert.
- **Objekte anlegen und zerstören** (zweite Runde vom selben Tag). Kleine Objekte kommen auch mit Threads aus einem Pool ([NATIVE_BACKEND](NATIVE_BACKEND.md)), jeder Thread hat seinen Teil. Ein Konstruktor schreibt
  `this.x = x` selbst (`DirectSetField`, `ownFields`), wenn das Feld höchstens eine Zahlprüfung braucht; den Helfer nimmt nur noch ein fire-Thread, der in ein Objekt der Globalen schreibt (`foreignObj`). `alloc`: nie
  gestartet 53,7 -> 37,4 (**-30 %**), gestartet 54,9 -> 38,9 (**-29 %**); `tree` 12,3 -> 11,4 und 17,0 -> 16,0; die übrigen gleich (±2 %). Vier Threads, die zugleich je 5 Millionen Objekte anlegen: 0,53 statt 1,35 s.
- **Was bleibt:** Läuft ein Thread, kostet jede Frage „lebt das Objekt?“ an ein Objekt der Globalen etwa 15 Instruktionen mehr (`leafAliveDom`); davon kommt der Rest bei `list` und `method`.

#### Was Module noch verlieren

Ein Programm aus Modulen (`--linkage static/shared`, `FIRE_MODULES=1`) kennt weniger als eines in einem Stück. Millionen Instruktionen (Callgrind, wie oben; `FIRE_MODULES=1`; Programme mit einem Thread, der nie startet -
Module rechnen immer mit Threads):

| Programm | ein Stück | Module | | Programm | ein Stück | Module |
|---|---|---|---|---|---|---|
| `lambda` | 13,0 | 10,5 (vorher 49,1) | | `fib` | 4,9 | 5,1 (vorher 6,5) |
| `array` | 42,4 | 43,3 (vorher 78,8) | | `shapes` | 4,9 | 5,4 (vorher 6,0) |
| `list` | 11,7 | 11,7 (vorher 21,6) | | `string` | 48,9 | 52,5 (vorher 54,4) |
| `method` | 18,2 | 21,0 (vorher 31,0) | | Aufrufe über ein Interface | 16,3 (vorher 24,2) | 16,2 (vorher 39,2) |
| `words` | 27,6 (vorher 30,2) | 33,9 (vorher 48,1) | | `List<int>`: `Add`, `l[i]` | 8,7 | 9,1 (vorher 23,3) |
| `alloc`, `tree` | | gleich | | `foreach` über eine Liste | 35,2 | 34,4 |

**Zahlen als C-Zahlen** gibt es seit dem 30.12.2026 auch in Modulen: den C-Rumpf (`CAbiOf`), die Kopien für Zahlen (`NumberCopy`) und die bekannten Lambdas (`lamIs`), jeweils für die eigenen Funktionen des Moduls (Fälle 4720, 4730, 4740, 6203).
Von ui haben 497 Funktionen so eine Fassung; sein Maschinencode ist dadurch 1,2 % kleiner, die Übersetzungszeit gleich.

**Aufrufe in ein anderes Modul** gehen seit dem 31.12.2026 mit C-Zahlen, wo die Methode `defined`-Zahlen nimmt oder gibt ([NATIVE_BACKEND](NATIVE_BACKEND.md#parameter-und-rückgaben-als-c-typen)); `l.Add(zahl)` und `l[i]` einer Liste aus `core` stehen an der Aufrufstelle,
und private Felder einer Bibliothek haben ihren deklarierten Typ (Fall `linkage/numbers-across-modules`). Mit `resume` - auch in jeder Bibliothek mit linkage `shared` - gibt ein C-Rumpf seitdem ebenfalls eine C-Zahl zurück; vorher war es immer ein Value.
Eine Schleife mit 200 000 Aufrufen von `UI.M.Max` und `UI.M.Clamp` braucht 10,2 statt 36,1 Millionen Instruktionen (`-O1`). Ein Programm mit ui ist dabei 0,2 % kleiner, und Generator und C-Compiler brauchen nicht länger.

**Zweite Runde vom 31.12.2026:**

- **Globale des Hauptprogramms**, die nur das Hauptprogramm benutzt, sind auch in Modulen C-Variablen (`PromotableGlobals`, Fall 5510). Das brachte `array`, `list` und `method` am meisten.
- **Kleine Funktionen** haben auch in Modulen keinen Trace-Frame und keine Stack-Prüfung mehr, solange nichts schiefgeht (Fall 6566).
- **Was eine Methode einer Bibliothek sicher gibt** (nichts, eine Zahl, einen bool), weiß das Programm aus ihrem Bytecode (`CodeReturnType`). Ein Override gibt dasselbe (SPEC 5.1). Die Angabe gehört zum Hash der Schnittstelle (`fgAbiProto`).
  Ausnahme: Eine Methode, die `undefined` gibt, darf ein Plugin durch eine mit beliebigem Ergebnis ersetzen; ein Programm, das Plugins laden kann, verlässt sich dort auf nichts (`linkage/plugin-result-types`).
- **Verteiler**, deren Ergebnis eine Zahl ist, legen in einer Schleife keine Liste je Runde mehr an (`xDispatchList`).

**Dritte Runde vom 31.12.2026:**

- **Zahlen durch einen Verteiler** ([NATIVE_BACKEND](NATIVE_BACKEND.md#zahlen-durch-einen-verteiler), Fall 6985): Aufrufe über ein Interface und von überschreibbaren Methoden geben Zahlen als C-Zahlen weiter. Über ein Interface
  sind Module damit so schnell wie ein Stück, und beide sind schneller als vorher.
- **Überschreibbare Methoden einer Bibliothek** (`shared`), 300 000 Aufrufe mit Zahlen: gehört das Objekt zur Bibliothek, 13,4 statt 41,6 Millionen Instruktionen (**-68 %**). Hat das Programm die Klasse überschrieben, sind es 114
  statt 160 (**-28 %**): Das Verpacken bleibt, aber die Suche nach dem Namen merkt sich ihre Treffer.
- **`Dictionary` und Texte:** Bei einer Spezialisierung wird erst die Art der Argumente geprüft, dann das Typargument; `d[k] = v` ruft die Methode direkt statt über den Namen; das Ergebnis der Hash-Funktion ist als int bekannt.
- **Kopien für Zahlen** gibt es auch für Methoden, die schon wegen eines anderen Parameters einen C-Rumpf haben (Fall 6986). Eine Schleife mit `int Half(int a)`, die manchmal `undefined` gibt, und `int Plus(int a, int b)`
  braucht 2,0 statt 10,0 Millionen Instruktionen.
- Der Preis: Ein Programm mit ui wird 1,0 % größer (Maschinencode, `-O1`), der C-Compiler braucht 2 % länger.

Was Module heute noch auslassen (die Muster dazu stehen in den `.cgen-contains` unter `%one piece`):

1. **Verteiler für ein Interface** (Fall 4710): Jedes Modul kann das Interface erfüllen, für fremde Klassen bleibt der Weg über den Namen. Eigene Klassen werden direkt gerufen.
2. **Texte und `Dictionary`** (`words`, +23 %): Die Methoden von `Dictionary` und `HashTable` laufen mit Values im Modul `core`.
3. **Methoden, die ein anderes Modul überschreibt**, bekommen ihre Zahlen weiter als Values und werden über den Namen gefunden.
4. **`foreach` über eine Liste** (Fälle 5556, 6563): Der Weg über den Enumerator steht weiter daneben. Das kostet nur Platz, keine Zeit.
5. **Schreiben eines statischen Feldes**: ein Abschnitt, denn ein anderes Modul kann Threads haben. Gegen ein Programm in einem Stück mit Threads ist das gleich schnell (9,8 und 10,1), ohne Threads braucht es 6,2.

#### Zahlen, die `undefined` sein dürfen

Frage des Besitzers vom 31.12.2026: Lassen sie sich trotzdem schnell übergeben, und lohnt ein eigener C-Typ dafür?

Ist das Argument am Aufruf sicher eine Zahl, geht es als C-Zahl in eine Kopie der Methode, auch wenn der Parameter kein `defined` trägt. Als Value gehen nur Argumente, die wirklich `undefined` sein können, Aufrufe in ein anderes
Modul ohne `defined` und Ergebnisse, die `undefined` sein können. Eine kleine C-Messung (ein Parameter und ein Ergebnis, `gcc -O2`, 100 Millionen Aufrufe; Windows unter Wine):

| Übergabe | Instruktionen je Aufruf | Linux | Windows |
|---|---|---|---|
| Value (16 Bytes) | 22 | 1,13 ns | 1,49 ns |
| Zahl und Kennzeichen (16 Bytes) | 16 | 0,98 ns | 1,41 ns |
| `int[32]` und Kennzeichen (8 Bytes) | 21 | 0,98 ns | 1,31 ns |
| Zahl mit einem reservierten Wert für `undefined` (8 Bytes) | 14 | 1,11 ns | 1,14 ns |
| nur die Zahl | 13 | 1,07 ns | 0,98 ns |

Ein eigener Typ spart also höchstens 0,15 ns je Aufruf unter Linux und 0,35 ns unter Windows. Der reservierte Wert ist der schnellste unter Windows, nimmt einem 64-Bit-int aber einen gültigen Wert. In allen Paketen sind 2838 Parameter
für Zahlen `defined` und 428 nicht; bei den Ergebnissen sind es 688 und 865. Nicht gebaut: Der Gewinn ist klein, und jede Stelle, die Values erwartet, müsste umrechnen.

#### Wie viele `return` hat eine Methode?

In ui (1754 Funktionen ohne die Helfer der Enums) im Schnitt 1,6; 64 % haben genau eines, 23 % zwei, 5 % vier oder mehr. Jedes wiederholt das Aufräumen der Funktion. Ein gemeinsamer Ausgang für gleiche Folgen
(Prototyp am erzeugten C) machte den Maschinencode von ui nur 1,8 % kleiner, davon fast die Hälfte in den Enum-Helfern; er ist deshalb nicht gebaut. Gebaut ist dafür die **Tabelle für `Name`, `Parse` und `IsDefined`**
eines Enums (`xChainAt`): statt einer Abfrage je Mitglied ein Nachsehen (`constAt`, `constAtNumber`, `constAtText`), bei fortlaufenden Werten ohne Suche. Der Bytecode und damit die VM bleiben, wie sie sind.
Der Maschinencode von ui schrumpft durch die Tabellen und das direkte Schreiben im Konstruktor zusammen von 11,17 auf 10,98 MB (-1,8 %), so viel wie der gemeinsame Ausgang gebracht hätte.

**Rekursion und statische Zahlen (01.01.2027).** `gcc -O2`, Millisekunden:

| | vorher | nachher | C |
|---|---:|---:|---:|
| `fib(40)` | 468 | 189 bis 215 | 161 |
| `fib(40)` in einem Programm mit Threads | 1081 | 733 | |
| statische Zähler (`R.moves++`, `R.kept += n`) | 200 | 54 | |

* **Der letzte Aufruf einer Rekursion** braucht keinen Test auf eine Ausnahme mehr, wenn in derselben Zeile schon einer davor steht und dahinter nur noch gerechnet wird (`RecursionEnd` in `trace.c`): gcc macht
  aus ihm eine Schleife. Nur für Funktionen ohne Trace-Rahmen, nie mit `resume` oder im Debug-Build. Eine Folge: eine Rekursion, die *nur* über diesen letzten Aufruf nie endet, während der davor zurückkehrt,
  läuft nativ endlos statt `StackOverflowException` zu werfen; die VM wirft weiter.
* **Mit Threads** zählt der Test auf andere Threads am Eingang (`FIRE_POLL_GUARD`) nicht mehr als etwas, das werfen kann: einfache Funktionen haben auch dort keinen Trace-Rahmen mehr.
* **Statische Felder** mit `defined int`, `float` oder `bool` werden als C-Zahl gelesen, und beim Schreiben entfällt die Prüfung, wenn der Wert den Typ schon hat (`StaticNumberType`). Mit Threads gilt nur der
  Typ, gelesen wird wie bisher. Nicht im Debug-Build, nicht bei Feldern, deren Adresse genommen wird, und nicht über Modulgrenzen. Fälle 7012 und 7013.
* **`frozen`-Objekte** (2.1.2027): `this.f = x` im Konstruktor einer `frozen`-Klasse schreibt das Feld direkt wie bei einer Klasse (`DirectSetField`); vorher ging jeder Schreibzugriff über die
  allgemeine Funktion `sf_`, die die Kette der entstehenden Objekte absucht. Ein Konstruktor läuft nur auf dem Objekt, das ein `new` gerade macht. Die Prüfung am Ende des Konstruktors
  (`frozenCtorEnd`) sieht nur noch Felder an, deren Typ nicht schon alles sagt (`FrozenFieldProven`: Zahl, `bool`, `char`, `word`, Text, eine `frozen`-Klasse), und entfällt ganz, wenn keines
  bleibt. `copy x` und damit `r with { ... }` kopieren ein Objekt, dessen Felder nur Zahlen, Texte und `undefined` halten, ohne den Kopierer mit seinen Tabellen (`deepCopy`; gilt für jede
  Klasse, auch in der VM). Befehle je Objekt mit zwei `int`-Feldern (callgrind, gcc -O2): Klasse 326, `frozen` 418 statt 588, `with` 573 statt 2010. Fall 7015.

### Nicht gemessen

* Zeit statt Instruktionen; clang, MSVC, ARM und die kleinen Ziele; `-i 16` und `-i 32` über alle Fälle; Builds mit `static`, `shared` und Plugins.
* Der zweite Eingang selbst (nur seine Obergrenze); in den Tabellen der Nachmessung für das ui-Programm stammt sie vom Stand davor mit Punkt 5 (362,7 -> 347,9).
* Programme mit Einheiten: Zahlen mit Einheit haben keinen Eintrag.
* Der Prüfstand fragt bei einer Liste die Klasse, nicht das Typargument; dafür stehen nur die gleichen Ausgaben.
* Ganz spark; die Tests von `packages/ui`.

## Schritte

Der alte Plan, mit dem Stand vom 26. Dezember; was jetzt gilt, sind die [Pakete](#pakete).

| # | Schritt | Stand |
|---|---|---|
| 1 | Der Typ überlebt seine Prüfung (`OP_GuardTopType`, `foreach`) | gebaut (Paket B) |
| 2 | Was die Fragen 2 und 3 entscheiden; Speichern eines zerstörten Objekts | gebaut |
| 3 | Seitentabelle, nur mit `FIRE_TYPE_ASSERT` | gebaut (Paket B); der Prüfstand läuft über alle Fälle |
| 4 | Der Generator benutzt die Tabelle | gebaut (Paket B) |
| 5 | Aufrufe mit C-Ergebnis auch nach `CopyArgs` und `OverloadHint` | nicht einzeln gemessen |
| 6 | Zweiter Eingang | nicht gebaut ([gemessen](#gebaut-und-gemessen)) |
| 7 | „Lebt noch“ einmal je Variable | in geradem Code 0 %; erst als Analyse über Aufrufe (Punkt 10) |

## Die VM

Die Messung vor dem Bau; was davon gebaut ist und was es brachte, steht [oben](#gebaut-und-gemessen).

callgrind über `forge bytecode` und eine VM mit -O2 (26. Dezember). **Ohne Wächter**: `GuardLocal`, `GuardTop`, `GuardTopType` und `GuardLocalType` tun nichts - die Obergrenze für
jede Typinformation über Parameter und Variablen. **Operator, Klasse**: zwei Zwischenspeicher in `vm_run.c`, ohne neues Format. **Ganzzahlen**: `Add`, `Sub`, `Mul`, `Lt` und die
Vergleichssprünge fragen nach keiner Art (nur zum Messen, das wäre `AddInt`).

| Programm | heute | Ohne Wächter | Operator | Klasse | `float` ohne Aufruf | Ganzzahlen |
|---|---|---|---|---|---|---|
| Suchbaum | 1808,6 | -10 % | **-8 %** | **-6 %** | 0 % | - |
| n-Körper | 833,9 | -2 % | 0 % | -1 % | -3 % | - |
| Interface-Aufrufe | 355,3 | -8 % | 0 % | +2 % | -1 % | - |
| Bestellungen | 632,9 | -11 % | -2 % | -3 % | 0 % | - |
| Lexer | 600,7 | -10 % | 0 % | 0 % | 0 % | - |
| linq | 407,9 | -9 % | 0 % | -1 % | 0 % | - |
| `loop` | 717,4 | 0 % | 0 % | -1 % | +1 % | -13 % |
| `fib` | 292,3 | -10 % | 0 % | 0 % | +1 % | -5 % |
| `array` | 171,8 | 0 % | 0 % | -1 % | +1 % | -8 % |
| `float` | 997,4 | 0 % | 0 % | -1 % | -4 % | - |

* **`n == undefined` sucht jedes Mal einen Operator.** Steht links ein Objekt, bildet `vmBinaryOperator` den Namen `operator==` und sucht ihn in der Klasse, auch wenn es ihn nicht gibt.
  Ein kleiner Speicher „diese Klasse hat diesen Operator nicht“ reicht. Kein Typ, sicher.
* **Eine bestandene Klassenprüfung merkt sich die Klasse** an der Stelle im Bytecode, wie Felder und Methoden es tun (`vmIc`). Beides mit `float` ohne Aufruf zusammen: Suchbaum -13 %, Bestellungen
  -5 %, n-Körper -4 %, sonst -1 bis +1 %. Wechselt die Klasse an einer Stelle ständig (Interface), kostet der Speicher 2 %: nach einem Fehlgriff nicht neu schreiben.
* **Eigene Opcodes**: eine Runde von `loop` (`sum = sum + i % 7`) sind 717 Instruktionen, mit `AddInt`, `LtInt`, `ModInt` 625. Dafür müsste die Tabelle in die Programmdatei
  (Format, Feature-Stufe), und die VM müsste einer Datei glauben, die auch jemand anders geschrieben haben kann. **Weiter nicht machen**: in `loop` sind 27 % die Schleife der VM
  selbst, nicht die Frage nach der Art.
* Was in der VM viel kostet, ist der Aufruf: `vmPushCall` und `vmReturn` sind beim Suchbaum 27 %, bei den Interface-Aufrufen 27 %. Auch das ist kein Typ.

## Offene Fragen

Offen ist keine mehr. Der Umbau selbst ändert nichts Sichtbares: Ausnahme, Ort und Stack-Trace bleiben ([zweiter Eingang](#entwurf)), Debug-Builds behalten ihren Code. Die Fragen
betreffen Stellen, an denen der Typ heute nicht stimmt.

**1. Ein Native mit falsch erklärtem Ergebnis.** Ein Native sagt `string` und gibt eine Zahl. Heute geht sie weiter, bis etwas scheitert; mit typisiertem Code läse das Programm
falschen Speicher.

```
string s = native_name()   // gibt 5
print(s.Length)            // heute frühestens hier ein Fehler; Vorschlag: Ausnahme in der Zeile davor
```

(Aus dem Code gelesen, nicht mit einem Native nachgestellt.) *Empfehlung*: einmal am Rücksprung prüfen, wie heute schon bei `int`, `float`, `bool`. **Umgesetzt am 26.12.2026** ([DECISIONS](../DECISIONS.md), Nachtrag 25.12.2026 (11)); die Beispiele hier zeigen den Stand davor.

**2. `&&` und `||` mit `any` im lax-Modus.** Die Prüfung sagt `bool`, der Wert ist der rechte Operand (VM und nativ gleich):

```
any five = 5
bool r = true && five      // Warnung TC001
print(r)                   // 5
```

*Empfehlung*: der Operand wird geprüft wie eine Bedingung (Ausnahme in Zeile 2). Sonst bekommt so ein Ausdruck keinen Eintrag, und `bool` heißt weiter nicht immer `bool`. **Umgesetzt am 26.12.2026.**

**3. `word ^ negativ`.** Nach [SPEC](SPEC.md) bleibt ein `word` hoch `int` ein `word`; zur Laufzeit ist es ein `float` (VM und nativ gleich):

```
word p = 2
print(p ^ -1)              // 0.5
word w = p ^ -1            // ArgumentException: A word takes an int or a word, not Float
```

*Empfehlung*: 0, wie bei `int` (`a ^ -1` ist 0 für `int a = 2`). **Umgesetzt am 26.12.2026.**

**4. `trust` in Release.** `trust u` lässt die Prüfung weg, der Wert kann `undefined` sein, obwohl der Typ `defined int` ist. Heute wirft oft der Parameter dahinter:

```
static defined int Twice(defined int x) { return x * 2 }
int u
print(M.Twice(trust u))    // heute: ArgumentException am Parameter
```

*Empfehlung*: so lassen: ein `trust` bekommt keinen Eintrag, der Aufruf nimmt den geprüften Eingang. **Anders entschieden am 29.12.2026:** `trust` prüft einmal und wirft.
