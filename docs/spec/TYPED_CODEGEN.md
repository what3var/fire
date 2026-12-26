# Typen der Prüfung im erzeugten Code

**Status: Vorschlag, 25. Dezember 2026.** Nichts davon ist gebaut; die Zahlen kommen aus einem Prototyp. Die offenen Fragen stehen am [Ende](#offene-fragen).

Die Typprüfung von forge (`native/forge/typechecker*.c`) beweist Typ, Einheit und `defined` der Ausdrücke. Der Generator (`native/forge/gen/*`) leitet Typen aus dem Bytecode
noch einmal her, schwächer, und schreibt darum Prüfungen und `Value`s, die schon bewiesen sind. Dieses Dokument sagt, was verloren geht, was es kostet, was man nicht
glauben darf, und in welchen Schritten man es ändert. Grundsatz: „Der Compiler beweist, die Laufzeit wiederholt es nicht“ ([TYPING.md](TYPING.md)).

## Kurz

* **Empfehlung**: eine Seitentabelle je `FcChunk` (Adresse -> Typ des Werts oben auf dem Stapel), geschrieben von der Prüfung über den Compiler, gelesen vom Generator, der
  damit seine eigenen Typen verfeinert. Danach Funktionen mit einem zweiten, ungeprüften Eingang.
* **Der Gewinn ist mäßig**: die Tabelle bringt 0 bis 21 % der Instruktionen (ein UI-Programm 5 %), der zweite Eingang höchstens weitere 0 bis 10 %. Schleifen über Listen und
  Rechnen in Schleifen gewinnen fast nichts: dort hat der Generator die Typen schon.
* **Der größere Rest ist kein Typ**: die Prüfung auf zerstörte Objekte (`leafAlive`) macht 9 bis 28 % aus, und kein Typ beweist, dass ein Objekt lebt.
* **Die VM** gewinnt höchstens 1 bis 6 % und bräuchte dafür ein neues Dateiformat: nicht machen.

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

**Drei Stellen, an denen es im C sichtbar ist** (ein Suchbaum mit `Node`-Parametern):

1. `OP_GuardTopType` und die Prüfung in `foreach` **vergessen** den Typ, statt ihn zu setzen. `Node at = this.root` macht eine Variable ohne Typ, und jedes `at.key` sucht das Feld
   über seinen Namen (`gf_key`).
2. Jede Funktion prüft Klassen- und nullable Zahlen-Parameter am Anfang selbst (`isof_Node`, `guardSlotV`), auch wenn jeder Aufrufer sie bewiesen hat.
3. Eine Methode mit C-Ergebnis wird über die `Value`-Hülle gerufen, sobald `CopyArgs`, `OverloadHint` oder `SetTypeArgs` davorsteht.

## Was es bringt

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
| `true && five` mit `any five = 5` (lax) ist 5, nicht `bool` | 0070 | kein Eintrag für `&&`, `\|\|` ([Frage 2](#offene-fragen), umgesetzt: es wirft) |
| `word ^ -1` ist ein `float`, die Prüfung sagt `word` | 2700 | kein Eintrag ([Frage 3](#offene-fragen), umgesetzt: ein `word`) |
| `trust u` ist `undefined`, die Prüfung sagt `defined` | 3080 | kein Eintrag ([Frage 4](#offene-fragen)) |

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
* Eingetragen wird nur: `int`, `float` ohne Einheit und in der Breite des Programms, `bool`, `word`, Klasse, Interface; jeweils mit oder ohne `defined`. Später Arrays und
  Typargumente.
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

## Schritte

Jeder lässt sich einzeln einbauen und messen.

| # | Schritt | Aufwand | Messung | Risiko |
|---|---|---|---|---|
| 1 | Der Typ überlebt seine Prüfung (`OP_GuardTopType`, `foreach`) | sehr klein, ein Dutzend Zeilen | Suchbaum -4 %, Lexer -2 %; linq +1,5 %, erst mit Schritt 4 besser | keins: die Prüfung steht davor |
| 2 | Was die Fragen 2 und 3 entscheiden (das Speichern eines zerstörten Objekts in ein Feld ist behoben, Kosten unter 1 %) | klein | - | sichtbar |
| 3 | Seitentabelle, nur mit `FIRE_TYPE_ASSERT`: der Generator benutzt sie noch nicht | klein | Meldungen über alle Fälle: 0 | keins |
| 4 | Der Generator benutzt die Tabelle | klein | Interface -12 %, `string` -21 %, linq und ui -5 % | mittel, durch Schritt 3 gedeckt |
| 5 | Aufrufe mit C-Ergebnis auch nach `CopyArgs` und `OverloadHint` | klein | noch keine | gering |
| 6 | Zweiter Eingang für Klassen, Interfaces, nullable Zahlen; Konstruktoren prüfen einmal | mittel | höchstens: Suchbaum -10 %, `Dictionary` -8 %, `listparam` -6 %, ui -3 % | mittel |
| 7 | Eigene Aufgabe: „lebt noch“ einmal je Variable statt je Zugriff, solange kein Aufruf und kein `delete` dazwischensteht | mittel bis groß | höchstens 9 bis 28 % | hoch: Threads, Destruktoren |

Schritte 1 bis 4 zuerst; ob 6 sich lohnt, zeigt Schritt 5. Schritt 7 hat den größten möglichen Gewinn, hängt aber nicht an den Typen.

## Die VM

Anteil der Wächter an den Instruktionen der VM (`GuardLocal`, `GuardTop`, `GuardTopType`), mit callgrind je Zeile von `vm_run.c`:

| Suchbaum | n-Körper | Lexer | linq |
|---|---|---|---|
| 6,1 % | 2,6 % | 2,2 % | 0,6 % |

Das ist die Obergrenze für weggelassene Wächter. Rechnen mit eigenen Opcodes (`AddInt`) spart von `Add` nur die Frage nach der Art; `Add` hat ganz 0,0 bis 2,3 %. Dafür müsste die
Tabelle in die Programmdatei (Format, Feature-Stufe), und die VM müsste einer Datei glauben, die auch jemand anders geschrieben haben kann. **Nicht machen.**

## Offene Fragen

Der Umbau selbst ändert nichts Sichtbares: Ausnahme, Ort und Stack-Trace bleiben ([zweiter Eingang](#entwurf)), Debug-Builds behalten ihren Code. Die Fragen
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

*Empfehlung*: so lassen: ein `trust` bekommt keinen Eintrag, der Aufruf nimmt den geprüften Eingang.
