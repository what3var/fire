# Entscheidungen

Hier stehen Fragen zur Sprache und zur Laufzeit, die eine Entscheidung brauchen oder bekommen haben. Jeder Eintrag nennt den Stand
(**offen**, **entschieden**), die Frage, was dafür und dagegen spricht und - sobald entschieden - was gilt und wo es umgesetzt ist.
Neue Einträge kommen oben in ihren Abschnitt. Was nur noch Arbeit ist, steht in [ROADMAP.md](ROADMAP.md).

## Offen

### Lizenz der eingebauten Bitmap-Schriften und Zwischengrößen (26.12.2026)

**Hinweis des Besitzers, 26.12.2026** (wörtlich): **"Schau mal hier, die sollen auch unter CC BY-SA 4 sein https://int10h.org/oldschool-pc-fonts/"**

Unsere Tabellen 8x14 und 8x8 sind die Schriften IBM EGA und IBM CGA dieses Pakets (von VileR, CC BY-SA 4.0); angegeben war MIT nach `pcface`, das nur für dessen Programme gilt.

**Frage:** Kommen aus dem Paket IBM VGA 8x16 und IBM XGA-AI 12x23 als weitere Quellen dazu (für die Größen um 16 und um 23)? **Entschieden:** ja, beide.

Stand: Umgesetzt am 26.12.2026: Lizenztext, Kopf der Schriftdatei, der Info-Dialog von spark und `docs/graphics/fonts.md` nennen VileR, die Adresse und die Lizenz.
`"8x16"` und `"12x23"` gibt es als Schriften, und die Konsolenschrift nimmt je nach Größe die passende ([Tabelle](graphics/fonts.md#the-bitmap-fonts-in-other-sizes)).

**Antwort des Besitzers, 26.12.2026** (wörtlich): **"Ja das finde ich sinnvoll. es gibt einige schriftarten, die mit dem stil brechen (JPN12, IBM 7x15, IBM 12x20). Die 8x16 und 12x23 wirken aber relativ sauber"**

Umgesetzt, dazu gleich breite Balken in allen Größen ([Schriften](graphics/fonts.md)).

**Frage:** Ab Größe 21 kommt die Schrift aus der schlankeren 12x23; 28 ist wieder die verdoppelte 8x14, die normale Größe 14 bei 200 % Skalierung. Soll das so bleiben?

**Antwort des Besitzers, 26.12.2026** (wörtlich): **"28 so lassen"**

### Canvas in Markdown: andocken, Textfluss, Baum (26.12.2026)

**Wunsch des Besitzers, 26.12.2026** (wörtlich): **"Ich würde gerne in kürze einen pre-release machen. Dazu wäre der nächste schritt, die doku auf den neuesten stand zu bringen. Toll wäre, wenn wir vorab die canvases so
erweitern könnten, dass das konvolut an tabellen zur navigation, die am anfang der doku stehen, in ein treeview überführt würden. also ein aufklappbares inhaltsverzeichnis wie in vielen online-referenzdokus Wenn sich
das canvas dann auch in einem md erkennen ließe, und wir einfach die normalen md dateien um canvas elemente erweitern, brauchen wir die doku nicht doppelt pflegen. Zum layout wäre da folgendes hilfreich: * container im
canvas können docken (dock-left, dock-right, dock-top, dock-bottom als property - dann zählt nur noch die größe in die entsprechende richtung. * container im canvas haben eine textfluss-property (vor dem text oder
umschließend). Die kann man auch anders nennen und ein bool daraus machen (man schreibt dann nur flow oder sowas zu den properties) * ein treeview-container, der eine enthaltene verschachtelte liste parsed. Links müssen
wir natürlich übernehmen. So bleibt die Liste bspw auf github lesbar und nutzbar, und wir haben trotzdem in spark ein treeview"**

**Vorschlag:** ein `.md` mit einem Canvas-Element ist schon heute ein Canvas, und die Definitionen (`[container]: <…>`) zeigt kein anderes Programm; dabei bleibt es.

```markdown
[tree]: <dock=left w=280> "Contents"

- [First steps](tools/first-steps.md)
- Language
  - [Types](language/02-types.md)

[/]: <>

# fire documentation
```

- `dock=left|right|top|bottom` an `[container]` und `[tree]`: der Rand des Fensters (oder des umgebenden Containers), in der Reihenfolge der Datei; nur `w` (links, rechts) oder `h` (oben, unten) zählt. Der Text bekommt
  den Rest der Breite, angedockte Teile rollen für sich.
- `flow` (ein Wort ohne Wert): der Container steht an seiner Stelle im Text, und der Text umfließt ihn; mit `dock=right` am rechten Rand, sonst am linken. Ohne `flow` und ohne `dock` liegt er wie bisher mit `x`/`y` vor dem Text.
- `[tree]`: die verschachtelte Liste als `UI.TreeView`; Punkte mit einem Link öffnen ihn, Punkte ohne Link klappen nur auf.
- Ein `.md` mit angedockten Teilen öffnet sich als Seite (*Preview*), nicht als Fläche.

**Fragen:** (1) Bleibt der Baum stehen, wenn man daraus eine Seite öffnet, und die Seite erscheint daneben? Empfehlung: ja, die Seite ist im Baum markiert; so steht das Verzeichnis nur in `docs/README.md`.
(2) Entfällt das Umbenennen von `.md` in `.xmd`, wenn man das erste Canvas-Werkzeug benutzt? Empfehlung: ja, `.xmd` bleibt für neue Canvases.

**Antwort des Besitzers, 26.12.2026** (wörtlich): **"1: Wie wäre wenn wir ein link-target definierbar machen? Das könnte man ja auch auf dem übergeordneten container machen, damit wir nichts an den links machen
müssen. targets wären dann: * "page": ersetzt die seite mit der, die aus dem link kommt * "content": ersetzt den inhalt der seite selbst, nicht die container * "container": ersetzt diesen container * "new": öffnet den
link in einer neuen seite -> könnte man auch zum öffnen von beispielskripten oder projekten im codeeditor/ide nutzen. 2: Das fände ich als Ja/Nein/Abbrechen-Auswahl schön. So a la "Erweiterte Zeichenfunktionen machen
das Dokument zu einem Canvas. Nicht alle Elemente sind abwärtskompatibel zu Markdown. Möchtest du/Möchten Sie die Dateierweiterung von .md in .xmd ändern?""**

Stand: Umgesetzt am 26.12.2026 (`docs/tools/notes.md`, "Pages: docking, flow and trees"). Dabei festgelegt:

- Ohne `target` gilt `page`; ein Link im Text einer Seite mit angedockten Containern ersetzt den Inhalt (`content`). In den Ansichten *Surface* und *Text* und bei Dateien, die kein Markdown sind, gilt immer `new`.
- Zurück und Vorwärts gelten für `page` und `content`, nicht für `container`.
- Ein `.md`, das nur angedockte und umflossene Teile hat, bleibt eine Seite und öffnet sich in *Preview*; erst ein Element mit einem Platz macht daraus eine Fläche.
- `.fireproj` und `.firesln` öffnen sich über einen Link im Projektmappen-Explorer.
- Ja benennt um, Nein zeichnet im `.md` weiter, Abbrechen tut nichts.

### Heller und dunkler Modus des Fensters (26.12.2026)

**Wunsch des Besitzers, 26.12.2026** (wörtlich, Anfang): **"Ich habe noch eine kleine sache zum ui-paket: eine app sollte bei windows am besten anmelden, ob sie den hellen oder dunklen modus nutzt. Aktuell sind die mica
bereiche im hellen modus dunkel, wenn systemweit dunkel eingestellt ist."**

Stand: Umgesetzt am 26.12.2026: `Window.Dark` (`undefined` = wie das System), `UI.Root` setzt es auf sein `Dark`. Unter X11 geprüft; der Windows-Teil ist mit MinGW übersetzt, auf einem Windows-Rechner noch nicht angesehen.

(Unveränderliche Typen sind auf Wunsch des Besitzers zurückgestellt.)

### Lücken der Typisierung (gesucht am 25.12.2026)

Anlass ist die Frage des Besitzers in Nachtrag 25.12.2026 (11). Die kleinsten Programme lagen unter `tests/typeholes-found/`; alle sind behoben und jetzt Fälle der Suiten.

**Fragen** (jeweils mit Vorschlag):

1. `(t ? 3 : 1.5) / 2` ist 1 und `(f ?? 3) / 2` ist 1: der Ausdruck hat den Typ `float`, der Wert bleibt ein `int` (01). Vorschlag: der `int`-Zweig wird ein `float`.
2. `defined int x = u ? 1 : 2` mit einem `bool u` ohne Wert ist `undefined` (07). Vorschlag: Fehler beim Übersetzen, wie bei anderen Werten, die `undefined` sein können.
3. `override any H()` für ein `int H()` und `float:cm W()` für ein `float:m W()` eines Interfaces werden angenommen (04), mit `lax` auch eine Fassung ohne `defined` (15). Vorschlag: Fehler beim Übersetzen.
4. `c++` auf einer Variablen vom Typ eines Enums oder `char` speichert eine Zahl (06). Vorschlag: `char` geht zum nächsten Zeichen, beim Enum ist es ein Fehler beim Übersetzen (wie `c += 1`).
5. In einer generischen Klasse passt `List<T>` in eine `List<int>` (02). Vorschlag: Fehler beim Übersetzen; das ändert die zweite Ausnahme der Typbeziehung.
6. `l[0] += 100` auf einer `List<byte>`, einem `Dictionary` und einer Eigenschaft wirft, eine Variable, ein Feld und ein Array schneiden ab (20). Vorschlag: überall abschneiden.
7. `Json.Deserialize<Dictionary<string, int>>("{\"a\": 5}")` ergibt ein leeres Dictionary (21). Vorschlag: es wird gefüllt.
8. Vorgabewerte, die nie passen (`byte a = 300`), fallen erst beim Aufruf auf (19). Vorschlag: Fehler beim Übersetzen.

**Antwort des Besitzers, 26.12.2026** (wörtlich; die Nachricht bricht bei 4 ab): **"1: Ja, float hat hier vorrang. Das inline-if soll soweit möglich einen gemeinsamen ergebnistypen haben. wenn es kein wert ist und es kein
gemeinsames interface gibt, wird es ein any. unter werten wird aber solange konvertiert, bis wir im zweifel bei einem floattyp sind 2: Wenn die bedingung keinen defined typ ergibt (zb "bUndefined ?? false"), dürfen wir das
nicht übersetzen. Das sehe ich auch so. 3: Da bin ich auch deiner Meinung. Die Einheit korrekt zu definieren ist essentiell. Die Umrechnung in diesem Fall müsste wenn ich mich nicht irre ja sogar implizit beim return geschehen.
4: Beim enum wäre schön, wenn wir mit"**

**Ergänzung zu 1** (wörtlich, 26.12.2026): **"Zu eins noch eine erweiterung, wo ich das sehe. Wenn wir mit fester breite mischen, muss natürlich die längste breite gewinnen. bei int[32] und int (nativ 64) ist das ergebnis int. bei
int[64] und int (nativ 32) ist es umgekehrt: das ergebnis ist int[64]"**

**Antwort des Besitzers, 26.12.2026, zweiter Teil** (wörtlich):

> **"4: Bei enums wäre schön, wenn man mit ++/-- zwischen einträgen springen kann. Der Typ darf sich natürlich auch weiterhin nicht ändern.**
>
> **5: Das muss gecastet werden. Wenn unpassende typen gecastet werden und das nicht absehbar ist, wirft es zur laufzeit. Wenn absehbar sollte es zumindest eine Warnung geben.**
>
> **6: Hmm das kann eine fiese falle werden. Wenn sich bspw eine schleife darauf verlässt, dass ein gewisser, zu hoher wert erreicht wird. Entweder warnen wird dann beim vergleich, oder (was mir lieber wäre) wir werfen eine
> overflow-exception. Die muss es dann auch für die anderen wertetypen geben.**
>
> **b = (b+100)!byte**
>
> **sollte ja eine valide alternative darstellen.**
>
> **Man könnte auch ein sprachfeature bereitstellen, dass das verhalten ändert. Wenn auf der linken Seite eine coercion steht, wird sie automatisch auf das ergebnis angewandt.**
>
> **Also bspw: b += 100 //wirft / b! += 100 //wirft immernoch**
>
> **b! = 1 + 2 + integerValue //funktioniert, so lange das ergebnis in b passt. würde ohne das ! werfen, da int nicht in byte geht / b$ += 100 //schneidet / b$ = ... //tut dasselbe**
>
> **Das wäre eigentlich praktisch oder? Gäbe es da konflikte von der Syntax her?**
>
> **7: Wie? Ich kann einem Dictionary einen Json-string zuweisen? Wie wird es dann gefüllt? Nur mit kompatiblen typen? Was passiert bei unpassenden? Im Prinzip fände ich das Feature ja wirklich cool**
>
> **8: Da sehe ich das wie du. Das sollte schon beim übersetzen knallen.**
>
> **Zu den anderen Fällen: Ich gehe davon aus, dass du genau die angesprochenen stellen änderst. bspw ist any in einem parameter auch lax tabu. Zu den defined-Feldern: Sie müssten auch in dem Fall den default-Wert annehmen. Was
> passiert denn, wenn ich vor Ende des Konstruktors versuche, ein uninitialisiertes Feld zu lesen? Bei den Wertetypen wäre das default-0 zu beginn des konstruktors schon schön. bei objekten bin ich mir unsicher"**

**Ergänzung** (wörtlich, 26.12.2026): **"4: Haben wir auch einen -- operator? Den sollten wir auch binden. Wenn nicht, fehlt der uns. Außerdem das gegenstück ++c und --c Zu 6 noch eine präzisierung: Eine OverflowException kommt
auch beim !-cast auf der linken seite. der castet ja nur den typ zum zieltyp hin. also bspw int zu byte. Einzig der $-cast wirft auch links nicht, da er nicht nur zum ziel hin castet, sondern auch passend schneidet. Da kann es
nur noch knallen, wenn die typen gänzlich inkompatibel sind 7: Ja, das wäre gut so. Punkt 9 hattest du nicht mit aufgeführt"**

**Einzelheiten, die dem Besitzer dann vorlagen:**

- **1:** Der gemeinsame Typ gilt für `?:` und ebenso für `??`: `int` und `float` werden `float` (der Wert wird umgewandelt), die längste Breite gewinnt (auch bei `float[N]`), `word` und `int` werden `int`, solange jeder `word`-Wert
  hineinpasst, sonst `float`; Klassen: gemeinsame Basis oder gemeinsames Interface; sonst `any`.
- **2:** `u ? 1 : 2` ohne `defined`-Ziel bleibt erlaubt und kann `undefined` sein.
- **4:** `c++`, `c--`, `++c`, `--c` springen zum Eintrag mit dem nächsthöheren (nächstkleineren) Zahlenwert; hinter dem letzten kommt eine `OverflowException`. `char`: das nächste Zeichen.
- **5:** `this!List<int>` wird Pflicht; ist der Fehlschlag absehbar, warnt `TC013`.
- **6:** `+=`, `-=`, `*=`, `++`, `--` werfen bei `byte`, `word`, `int[N]` und `int` eine `OverflowException`; `a + b` mit `int` läuft weiter still über, `float` ergibt weiter `Infinity`. `b! = x`, `b! += x` (prüfen), `b$ = x`,
  `b$ += x` (schneiden), auch für Felder und Elemente und für `any` und Klassen. `b!=1` bleibt der Vergleich; als Anweisung allein ist es ein Fehler. Auch rechts wirft `i!byte` die `OverflowException`, wenn eine Zahl nicht in
  den Bereich passt.
- **7:** Jeder Schlüssel des JSON-Objekts wird ein Eintrag; Unpassendes wirft mit Ortsangabe; als Schlüssel geht nur `string`.
- **`any` in einen Parameter:** `p = a` mit `int p` und `any a` ist auch mit `lax` ein Fehler; bei lokalen Variablen bleibt es bei Warnung und Prüfung zur Laufzeit.
- **`defined`-Felder:** Wertetypen haben ihren Standardwert von Anfang an, VM und nativ gleich. Bei Objekten ist das Lesen vor der Zuweisung oder ein `return` davor ein Fehler beim Übersetzen; wo das nicht erkennbar ist, wirft das
  Lesen zur Laufzeit.
- **9:** Die Einheit im Parameter zählt zur Laufzeit wie die im Ergebnis.

**Antwort des Besitzers, 26.12.2026** (wörtlich): **"6: Ja genau so. Auch die andere Exception wäre gut. 9: Ja, bitte passe das an. Ich bin da derselben meinung. auch da sollte die einheit zählen und damit nicht matchen Dann gehe die
Punkte gerne an."**

**Stand:** umgesetzt (unten).

**Umgesetzt (Typregeln), 26.12.2026**, VM und nativ, Fälle `types/6480` bis `6487` und `native/6480` bis `6496`:

- **1:** `a ? b : c` und `a ?? b` haben einen gemeinsamen Typ, und der gewählte Wert wird in ihn umgewandelt. Zahlen bis `float`, `char` mit `int` wird `int`, die längste Breite gewinnt (`int[32]` und `int` das `int` des Programms, `int[64]` und
  ein `int` mit 32 Bits `int[64]`). Zwei `int` mit Einheiten einer Dimension bekommen die feinere Einheit, sonst gilt die des ersten Werts; bei zwei Dimensionen behält jeder seine. Klassen: die gemeinsame Basis, sonst ein gemeinsames Interface, sonst `any`.
- **2:** Eine Bedingung, die `undefined` sein kann, ist mit einem `defined`-Ziel der Fehler `TC022`; `(u ?? false) ? 1 : 2` geht. Ohne `defined`-Ziel bleibt sie erlaubt.
- **3:** `any`, eine andere Einheit, eine andere Breite oder ein fehlendes `defined` im Ergebnis einer Implementierung oder eines `override` ist der Fehler `TC041`, auch mit `lax`. Eine Methode ganz ohne Ergebnistyp wird weiter nicht verglichen (seit 26.12.2026 doch, „Reste“).
- **5:** `List<T>`, `T[]` und jede andere Klasse mit einem Typparameter brauchen in generischem Code einen Cast in einen festen Typ.
- **8:** Vorgabewerte und Anfangswerte, die nie passen (auch eine falsche Einheit oder `undefined` für `defined`), sind Fehler beim Übersetzen.
- **`any` in einen Parameter** ist der Fehler `TC001`, auch für `ref` und das `value` eines Setters. Weiß der Typprüfer nur, dass er den Typ nicht kennt, bleibt es bei Warnung und Prüfung zur Laufzeit.
- **`defined`-Felder:** Zahlen, Strings und Enums haben ihren ersten Wert, bevor irgendein Konstruktor läuft. Bei Objekten ist das zu frühe Lesen oder ein `return` davor der Fehler `TC069`; ruft ein Konstruktor oder eine Basisklasse eine Methode,
  die das Feld liest, oder gibt er `this` weiter, wirft das Lesen. Kosten nativ: etwa 10 Instruktionen je Lesen, nur bei Feldern, die so früh erreichbar sind; ein Merker je Objekt (gerade in Arbeit oder fertig) wäre nicht billiger als der Vergleich selbst. (Für Objekte ersetzt am 29.12.2026: sie haben ihren Wert, bevor der Konstruktor der Basisklasse läuft.)
- **9:** Die Einheit im Parameter eines Lambda-Typs zählt zur Laufzeit: in `is of`, im Cast, als Typargument und beim Speichern. Ein Parameter ohne Einheit nimmt jede.
- **Die seltenen Fälle:** `1V * 6dB` ist ein `float` (10). Eine Sicht `IReadOnlyList<int>` auf ein untypisiertes Array prüft beim Lesen (11). Ein Lambda, das über `any` in ein Feld kommt, wird beim Speichern geprüft (17). Ein Zeiger kennt den Typ
  seiner Variablen, `*p = x` wird geprüft und umgewandelt (18). `copy!defined int[]` wirft bei einem Element ohne Wert (22). Ein Enum-Wert, der über `any` in ein `T` kommt, das `int` ist, wird seine Zahl (23).

**Umgesetzt (Rechnen und Überlauf), 26.12.2026:** `+=`, `-=`, `*=`, `/=`, `^=`, `++`, `--` prüfen das Ergebnis auf `byte`, `word`, `int[N]` und `int` (bei `#intwidth` das `int` des Programms), für jedes Ziel, in der VM und nativ; passt es nicht,
gibt es eine `OverflowException`, und das Ziel behält seinen Wert. Die Bit-Operatoren und Schiebungen (`&=`, `|=`, `#=`, `<<=`, `>>=`, `>>>=`) schneiden weiter: sie arbeiten auf Bitmustern. `a + b` allein läuft weiter um, `float` gibt weiter `Infinity`.
Ein Schleifenzähler, der nachweislich nicht überläuft, wird nicht geprüft. `b! = x`, `b! += x`, `b$ = x`, `b$ += x`, `b$++` gibt es für Variablen, Felder, Eigenschaften und Elemente; `b!=1` bleibt der Vergleich, und ein Vergleich, der allein als
Anweisung steht, ist der Fehler `E3215`. `x!byte`, geprüfte Zuweisungen und `copy!T` werfen bei einer Zahl außerhalb des Bereichs die `OverflowException` statt der `ArgumentException`, mit demselben Text; ein Array, das als Ganzes in keinen Puffer
passt, bleibt eine `ArgumentException`. `++`/`--` gehen bei einem Enum zum Eintrag mit der nächsten Nummer (gleiche Nummern zählen einmal; ein Wert ohne Eintrag geht zum nächsten darüber oder darunter) und bei einem `char` zum nächsten Zeichen, am Ende
eine `OverflowException`. Eine Breite bleibt in `var`, Lambda-Parametern, `foreach`, `[b, b]` und gefangenen Variablen erhalten. JSON prüft Breiten und schreibt und liest ein `Dictionary` als Objekt seiner Einträge; hat ein Schlüssel keinen Text (oder
beginnt er mit `$`), steht es als `{"$entries": [[Schlüssel, Wert], ...]}` da. Alte Texte mit den Feldern der Tabelle werden weiter gelesen. Einzelheiten: SPEC 1.1, TYPING 4.2.2, BYTECODE Stufe 15.

**Reste, 26.12.2026. Fragen** (mit Vorschlag): (1) `Reflect.Set(o, "b", 300)` speichert bei einem `byte`-Feld 300: die Breite prüfen. (2) Eine Methode ohne Ergebnistyp wird angenommen, obwohl das Interface einen
Typ verspricht: ein Fehler wie bei `any H()`. (3) `?:` mit zwei Einheiten, die nicht zusammenpassen (`t ? 1m : 2s`): eine Warnung.

**Antwort des Besitzers, 26.12.2026** (wörtlich): **"3: das sollte nur gehen wenn das Ziel von der Einheit her any ist oder sie coerced werden können. Sonst wäre mir ein Fehler zur Compilezeit lieber. 1 & 2 löse gerne wie
vorgeschlagen."**

**Umgesetzt, 26.12.2026** (Fälle `types/6522` bis `6524`, `native/6525` und `6526`): (1) Das Speichern in ein Feld prüft die Breite selbst, in der VM und nativ. Das schließt auch `o.b = v` über `any`, wenn zwei Klassen ein Feld gleichen Namens
mit verschiedener Breite haben; bisher wurde dort nichts geprüft. (2) `TC041`; verspricht das Interface `undefined` oder `any`, bleibt die Methode erlaubt. Ein `override` ohne Ergebnistyp folgt derselben Regel (nächster Absatz). (3) `TC006` als Fehler, auch mit `lax`, für `?:` und `??`. Eine reine
Zahl neben einer Einheit zählt dazu (`t ? 1m : 2`, `laenge ?? 0`), denn `float:m x = 2` ist auch sonst ein Fehler. Erlaubt ist es, wo das Ziel jede Einheit nimmt (`any x`, `float x : any`, ein Argument für `any`, ein Element
eines Literals, ein Text) und unter einem Cast. `var x = t ? 1m : 2s` ist ein Fehler, weil `x` die Einheit seines Werts bekäme und es keine gibt.

**Zwei Folgefragen, 26.12.2026** (mit Vorschlag): (1) `ref int` nimmt eine schmale Variable (`int[8]`, `byte`, ein Element eines `int[8][]`, `float[32]` an `ref float`), und die Methode kann 1000 darin speichern: ein Fehler
wie bei `defined int`. (2) Ein `override` ohne Ergebnistyp, obwohl die ersetzte Methode einen Typ verspricht: `TC041`.

**Antwort des Besitzers, 26.12.2026** (wörtlich): **"Beides als Fehler"**

**Umgesetzt, 26.12.2026** (Fälle `types/6528`, `types/6523`, `native/6529`): (1) `TC002`, auch mit `lax`, in beide Richtungen (`ref int[8]` nimmt auch kein `int`), für Variablen, Felder, Elemente, Lambdas und `ref T`. Die Breite des
Programms ist der einfache Typ (`int[64]` ist `int`). Über einen Empfänger vom Typ `any` ist es die `ArgumentException` am Anfang der Methode. Eine Methode mit `ref int[8]` ersetzt oder implementiert damit auch keine mit
`ref int`. (2) `TC041`; gibt die ersetzte Methode `undefined` oder `any`, bleibt der Ergebnistyp freiwillig.

9. Die Einheit im **Parameter** eines Lambda-Typs zählt zur Laufzeit nicht: `List<undefined lambda<float:m>>` ist dort derselbe Typ wie `List<undefined lambda<float:s>>`, beim Ergebnis nicht mehr. Vorschlag: sie zählt auch
   (gefunden beim Bau von Nachtrag 25.12.2026 (10)).

**Fehler gegen die SPEC**, ohne Frage: `var d = b` eines `byte` verliert die Breite (05); JSON prüft die Breite von Feldern und Elementen nicht (09); `any` in einen Parameter bleibt mit `lax` ungeprüft (12), ebenso
`ref T` (03) und `ref string` (13); ein `defined`-Feld bleibt nach einem frühen `return` des Konstruktors leer (08); eine Einheit geht nativ verloren (16); schmale Zahlen über gefangene Variablen und `foreach` (14); und
die seltenen 10, 11, 17, 18, 22, 23.

## Entschieden

### Nachtrag 26.12.2026: der Einrichtungsassistent, neue Oberflächen in FXML

**Wunsch des Besitzers, 26.12.2026** (wörtlich, mit zwei Bildern: eine schemenhafte Deutschland-Flagge und ein Entwurf der ersten Seite): **"Nun zum Einrichtungsassistenten: Titel: * Das "Willkommen in spark" in unserer Leiste oben kann
weichen, da es ja schon in der titlebar steht. Allgemein: * Die Seiten sind allesamt viel zu leer. Kannst du dir da etwas überlegen? * Die Wizard-Pages allgemein sollten in einer Scrollview sein. Aktuell verschwinden
sie manchmal hinter den Buttons. Die scrollview sollte sich also auf den verfügbaren Platz strecken. Die Höhe des Dialogs würde ich auf etwa zwei Drittel verringern Seite 1: * Anbei ist auch eine Idee für Seite 1. *
Die Auswahl für die Systemsprache sollte auch den Text "Systemsprache" haben. Oder "Automatisch". * Flaggen wären schön. Anbei ist eine Idee für eine schemenhafte Deutschland-flagge Seite 2: * Bei der Auswahl des
Themas könnten wir auch Beispielbilder anzeigen, um Platz zu schinden.. * Die Schriftgröße könnten wir hier noch abfragen. Seite 3: * Enthält bei mir üblicherweise nur die Zeile, dass git installiert ist. Können wir
das besser lösen? Seite 4: * Die anzeige der ausgewählten Compiler (rote box) und die beiden buttons, die momentan unter der liste sind, sollten darüber sein. Seite 5: * Kann prinzipiell so bleiben Seite 6: * Das wirkt
etwas chaotisch. Tu doch die Beschreibungen zu den Modellen als zweite Zeile in die Auswahlfelder. Das sollte schon reichen. Seite 7: * Das wirkt sehr gestaucht. Ich würde die Dateitypen zwei-spaltig auflisten.
Entweder erhöhen wir nur zusätzlich die margins, oder wir fügen noch dateityp-icons hinzu."** Zu den Bildern des Ergebnisses: **"Ja das sieht richtig gut aus 👍😊"**

**Wunsch des Besitzers, 26.12.2026** (wörtlich): **"Magst du zukünftige UI-Designs in fxml anlegen?"** Gilt ab jetzt: neue Oberflächen entstehen als `Name.fxml` mit `Name.fxml.fire`.

Stand: umgesetzt (`tools/spark/app/FirstStartView.fxml`, `FileTypeCard.fxml`, `FirstStartParts.fire`). Selbst gewählt: 512 statt 716 hoch (so passen die sieben Sprachen ohne Rollen), hinter den Seiten steht
blass ein großes Symbol, auf der ersten Begrüßungen in sechs Sprachen; die Schriftgröße ist die des Editors, mit einer Probe daneben; die Seite von git zeigt Name und E-Mail der Commits
(`git config --global`, geschrieben nur, was geändert wurde) und wofür spark git nutzt; Dateitypen zweispaltig mit ihren Icons, auch in den Optionen; die Zusammenfassung mit Symbolen. Die neue Anordnung der Compiler
gilt auch in *Extras > Toolchains*. Nebenbei behoben: eine `auto`-Zeile eines `Grid` war für einen umbrechenden Text in einer schmalen Spalte zu niedrig (`GridRowOfABreakingText`).

### Nachtrag 25.12.2026 (11): drei Stellen, an denen der Typ nicht stimmt; Speicher auf dem PC

**Fragen** (aus [TYPED_CODEGEN](spec/TYPED_CODEGEN.md)):

1. Ein Native, das `string` oder eine Klasse verspricht und etwas anderes liefert, wird nicht geprüft. Vorschlag: einmal am Rücksprung, sofort eine Ausnahme.
2. `bool r = true && five` mit `any five = 5` (lax) speichert 5 in ein `bool`. Vorschlag: es wirft.
3. `word ^ -1` ergibt 0,5, obwohl es laut SPEC ein `word` bleibt. Vorschlag: 0, wie bei `int`.
4. Auf dem PC kann eine zweite `OutOfMemoryException` (bei manchen Grenzen schon die erste) das Programm trotz des Vorrats beenden. Vorschlag: große Tabellen der Laufzeit wachsen bei knappem Speicher in kleineren
   Schritten.

Dazu die Schritte 1 bis 4 des Vorschlags (die Typen der Prüfung an den Generator).

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Setze bitte erst die 3 Regeln um und behebe den Speicherfehler. Gibt es noch weitere stellen, an denen die typisierung bricht?"**

**Stand:** 1 bis 4 in Arbeit; die Schritte des Vorschlags sind noch nicht entschieden. Weitere Stellen werden gezielt gesucht.

**Umgesetzt** (26.12.2026, Punkte 1 bis 4), VM und nativ:

1. Das erklärte Ergebnis jedes Natives eines Packages wird einmal am Rücksprung geprüft: `The result of '__t_pass' is a string, not Int.` (eine `ArgumentException` am Aufruf). `undefined` passt weiter, außer
   bei `defined string`. Ein Native, dessen C-Typ das Ergebnis schon beweist, wird nicht geprüft. Kosten: ein Vergleich, im Aufruf (128 Instruktionen) nicht messbar. Bei der Durchsicht der 581
   Natives der Packages und in 268 Fällen fand sich keine falsche Erklärung. `extern` und `inline c` haben keinen erklärten Typ für die Prüfung (`any`); dort prüft das Speichern.
2. `true && five` und `false || five` werfen wie `if (five)`: `A condition must be a bool, not Int.` Das Ergebnis ist immer ein `bool` oder `undefined`; die dreiwertige Logik bleibt. Dieselbe Lücke hatten `Where`,
   `TakeWhile` und `SkipWhile` in `linq`: ein Filter, der kein `bool` liefert, ließ das Element still weg und wirft jetzt. `!x`, `if`, `while`, `for`, `do` und `?:` haben schon vorher geworfen. (`&&=`, `||=` und `^^` gibt es
   nicht.)
3. `word ^ negativ` ist ein `word` wie bei `int`: 0, bei der Basis 1 ist es 1, bei der Basis 0 die `DivideByZeroException`, auch mit `^=`. Ist das Ziel ein `float`, gilt wie bei `int` die float-Potenz: `float f = w ^ -1` ist 0,5.
4. Speicher auf dem PC: Tabellen der Laufzeit wachsen bei Mangel um ein Achtel statt sich zu verdoppeln, der Pool der Objekte gibt leere Blöcke zurück, die Reserve (weiter 1 MB) wird in vier Teilen ausgegeben,
   und ein Thread wartet kurz, wenn andere sie gerade brauchen. Gemessen: 13 Programme füllen den Speicher mit Objekten, Strings, Dictionaries, Arrays,
   Lambdas oder in zwei Threads, je zwei oder drei Runden. Nativ (17 Grenzen von 40 bis 200 MB) wurde vorher in 101 von 221 Läufen jede Ausnahme gefangen, jetzt in 221; in der VM (7 Grenzen) vorher in 44 von 91, jetzt in
   89. Die zwei übrigen sind Threads bei 40 MB: unter etwa 62 MB passt dort schon der Stack des zweiten Threads nicht. Kosten im normalen Weg (callgrind, eine Schleife, die nur
   Speicher anfordert): keine; fängt das Programm die Ausnahme, 0,01 % für die Prüfung am Rücksprung der Schleife. ([STACKTRACE](spec/STACKTRACE.md#14-die-wächter-speicher-stack-absturz))

### Nachtrag 25.12.2026 (10): die Einheit im Ergebnis eines Lambda-Typs, Texte der Packages

**Fragen:** 1. Das Ergebnis eines Lambda-Typs darf keine Einheit haben: `float:m lambda<int>` ist ein Syntaxfehler, obwohl eine Methode `float:m` zurückgeben darf. Vorschlag: erlauben. 2. In den Packages `graphics`
und `io` stehen noch Meldungen im .NET-Stil ("(Parameter 'width')", "Access to the path ... is denied"). Vorschlag: umformulieren.

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Ja, beides so umsetzen"**

**Umgesetzt** (25.12.2026):

1. *Einheit im Ergebnis* (SPEC 4.3, "Units and arrays inside a lambda type"): `float:m lambda<int>`, `int:cm lambda<string>`, `float:any lambda`, `float:any m lambda<int>`, `float:m[] lambda` stehen überall, wo ein
   Lambda-Typ steht, auch als Typargument, im Cast, in `is of` und vor `lambda operator[]`. Ein Literal mit falscher bekannter Einheit ist `TC006`, der Aufruf rechnet um wie bei einer Methode (`x => 300cm` gibt `3m`).
   * Die Einheit gehört zum Typ: Zwischen zwei Lambda-Typen wird nichts umgerechnet, ein `int:m lambda` ist kein `int:cm lambda` (`TC001`), wie ein `int lambda` kein `float lambda` ist. `:any` nimmt jede Einheit.
     `List<float:m lambda<int>>` und `List<float:s lambda<int>>` sind verschiedene Typen.
   * Zur Laufzeit trägt das Lambda die Einheit seines Ergebnisses, soweit der Typprüfer sie kennt. `is of` und Cast nehmen dieselbe Dimension (der Aufruf rechnet um) und lehnen eine andere ab (`UnitMismatchException`, schon beim Speichern statt erst beim Aufruf). Was das Lambda
     nicht weiß (`x => x * 2s` ohne Typ bei `x`), prüft der Aufruf.
   * Eine Breite gehört nicht dazu: `int[32] lambda<int>` ist jetzt der eigene Fehler `E3208`. Eine Variable darf weiter `lambda` heißen (`float:m lambda = 3m`).
   * Keine neue Stufe des Bytecodes: Die Einheit steht im Typtext des Ergebnisses. Eine ältere VM prüft dort die Einheit nicht.
   * Mitbehoben: Hover und Deklarationsindex kannten `int[] lambda<...>`, `int lambda<int> lambda<string>` und `float:any m Name` an Mitgliedern nicht.
2. *Texte*: Die Meldungen von `io` und `graphics` und die von forge zu fehlenden Dateien sagen in eigenen Worten, was falsch ist, mit Name und Wert: `The file 'x' does not exist.`, `The folder of 'x' does not
   exist.`, `'x' is a folder, not a file.`, `'x' cannot be opened or changed: no permission, write-protected or in use.`, `'pixels' has 3 bytes, expected are 16 (2 x 2 pixels, 4 bytes each).` Die Arten der
   Ausnahmen sind dieselben. In den übrigen Packages stand keine solche Meldung mehr.

### Nachtrag 25.12.2026 (9): ein kleiner Speichervorrat für kleine Ziele

**Frage:** Der Vorrat für die `OutOfMemoryException` ist auf Windows, Linux und macOS 1 MB groß; DOS, Mikrocontroller und wasm haben keinen, dort endet das Programm, wenn der Laufzeit der Speicher ausgeht. Soll er
kleiner werden?

**Antworten des Besitzers, 25.12.2026** (wörtlich): **"Ein vorrat von ein paar kb müsste doch für eine oom-exception reichen, oder?"** und **"Ich könnte mir aber auch vorstellen, das je nach target zu entscheiden. Auf einem modernen Rechner fällt ein Mb nicht auf. Unter DOS ist es der unterschied zwischen machbar und nicht machbar. Die auswirkungen unterscheiden sich also extrem"**

**Vorschlag:** Auf dem PC bleibt es bei 1 MB. `dos32` und ESP32 bekommen etwa 4 KB, `dos16` und ESP8266 etwa 1 KB, einstellbar je Projekt (auch 0). Die Ausnahme kommt dort nur an den sicheren Punkten der
Schleifen, nicht beim Eintritt jeder Funktion. Vorher wird gemessen, um wie viel ein Programm wächst; ist es auf `dos16` zu viel, bleibt der Vorrat dort als Vorgabe aus.

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Kleinen Vorrat einbauen"**

**Umgesetzt am 25.12.2026:** Vorgaben: `dos32` und `esp32` 4096 Bytes, `dos16` und `esp8266` 1024 Bytes, `freertos`, `bios16`, `win16` und wasm keinen, PC und VM weiter 1 MB. Einstellbar mit `--memory-reserve`,
`"memoryReserve"` im Projekt (auch in den Projekteigenschaften von spark) und `"memoryReserve"` eines Ziels in `fire.native.json`; `0` schaltet ab.

* **Größe:** Ein Programm, das die Ausnahme nicht fängt (hello), und jedes mit `--memory-reserve 0` bleibt gleich groß. Sonst wächst es, gemessen als Datei (mittleres Programm / hello mit `try`/`catch`):
  `dos16` 449 374 → 451 133 (+0,4 %) / 129 135 → 130 658 (+1,2 %); `dos32` 367 810 → 368 439 (+0,2 %) / 142 550 → 147 251 (+3,3 %); ESP32 492 912 → 494 144 (+0,2 %) / 210 784 → 211 488 (+0,3 %);
  ESP8266 350 192 → 351 136 (+0,3 %) / 184 096 → 184 880 (+0,4 %). Im Arbeitsspeicher kommen der Vorrat und etwa 16 Bytes dazu. `dos16` bleibt damit unter 2 %, der Vorrat ist dort an.
* **Wo die Ausnahme kommt:** am Rücksprung einer Schleife, die Speicher anfordert, bei `return` aus einem `try`-Block und an dessen Ende. Kommt nichts davon, endet das Programm (oder der Thread) mit ihr als
  Ausnahme, die niemand fängt: Sie geht nie still verloren. Reicht der Vorrat nicht, endet das Programm mit "Out of memory." wie zuvor.
* **Geprüft:** in DOSBox-X (`dos16`, `dos32`) und QEMU (ESP32) mit Objekten, Strings, Dictionaries, Arrays und in einem Thread, jeweils zweimal. ESP8266 ist mit dem SDK gebaut und gemessen, aber nicht gelaufen.

### Nachtrag 25.12.2026 (8): offene Punkte, `try Name(...)` entfällt vorerst

**Frage:** Welche der offenen Punkte zuerst? Genannt waren unter anderem 4 (die tote Sprachform `try Name(...)`, SPEC 8.1.3), 5 (.NET-Typnamen in Meldungen zu fehlerhaften Projekt- und Paketdateien),
6 (unbenutzte C-Funktionen in `native/forge`), 7 (gcc-Warnungen beim Bau der VM), 8 (`List<undefined lambda<T>[]>` und `undefined lambda<float:m>` als Typargumente) und 12 (der Typprüfer gibt seine Ergebnisse an
den Codegenerator weiter).

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Mir persönlich sind Punkt 12 und 5-8 am wichtigsten. 4 kann aktuell sowieso nicht genutzt werden, oder? ich hab schon ideen für alternative verwendungen, aber vielleicht ist es besser, das erstmal zu entfernen."**

**Stand:** 4 bis 8 umgesetzt, 12 offen. `try Name(...)` ist entfernt (keine Native ist so markiert, niemand kann es benutzen); die Schreibweise bleibt damit für eine spätere Verwendung frei. Zu Punkt 12 kommt erst ein Vorschlag.

**Umgesetzt** (25.12.2026, Punkte 4 bis 8; Punkt 12 ist offen):

* **4:** `try Name(...)` ist entfernt, samt Opcode 43 und den Codes E4020, E4049 und E5005 (die Nummern bleiben frei). `try` steht in einem Ausdruck nur noch vor `sync`, `process`, `take`, `delete` und
  vor `TakeTo`, `TakeLocal`, `TakeUpwards` und `TakeGlobal`; alles andere ist der Fehler `E3036` (SPEC 8.1.3).
* **5:** Meldungen zu fehlerhaften Dateien nennen die Datei, die Stelle, was dort stehen muss und was dort steht: Projekt, Lösung, Package, glTF, `.fblocks` und `.fdata`, in forge und ember mit denselben Worten
  (`'imports[0].name' must be a string, not the number 5.`). Die Leser von `package.json` in forge sind jetzt so streng wie die von ember. Auch das Package `json` meldet eine fehlerhafte Datei in eigenen
  Worten mit Zeile und Spalte ab 1.
* **6:** Rund 40 unbenutzte Funktionen, Deklarationen und Felder in `native/forge`, `native/vm` und `native/base` sind entfernt; ember hatte keine.
* **7:** Die acht Warnungen waren berechtigt: siebenmal konnte ein langer Typname die Meldung abschneiden, einmal ein langer Pfad die Suche nach einem Package. Diese Meldungen haben jetzt keine feste
  Länge mehr; ein zu langer Pfad wird übersprungen. forge und die VM bauen mit gcc `-O2 -Wall` ohne Warnung.
* **8:** `List<undefined lambda<T>[]>` und `undefined lambda<float:m>` gehen überall, wo ein Typ steht, auch als Rückgabetyp (`int lambda<int>[] F()`) und in `is of`, Casts und den Typargumenten eines Aufrufs (SPEC 4.3).
  Keine neue Stufe des Bytecodes. Das Ergebnis eines Lambda-Typs hat weiterhin weder Einheit noch Breite.

### Nachtrag 25.12.2026 (7): `[RawAdd]` - das Anhängen an eine Liste ist ein Schritt der Laufzeit

**Frage:** Soll `List.Add` ein fest eingebauter Schritt der Laufzeit werden? Die VM führt den Rumpf von `Add` je Element als Bytecode aus (rund 4600 Instruktionen je Element mit `foreach`,
[BENCHMARKS](BENCHMARKS.md) Teil 8).

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Add einbauen"** - der genaue Entwurf wird vor dem Bauen gezeigt:

```fire norun
class List<T> : IEnumerable<T>, IReadOnlyList<T> {
    [RawList "count"] private T items[]
    private defined int count

    [RawAdd] public undefined Add(T value) {
        if (this.count >= this.items.length) { this.Grow() }
        ...                                   // Besitz übernehmen, wie heute
        this.items[this.count] = value
        this.count = this.count + 1
    }
}
```

* `[RawAdd]` steht vor einer Instanzmethode mit einem Parameter, in einer Klasse mit `[RawList "count"]`. Beim Aufruf legt die Laufzeit den Wert selbst hinter das letzte Element und zählt `count` hoch, wenn
  1. der Wert keinen Besitzer haben kann: Zahl, `bool`, String oder `undefined`,
  2. er in das Array passt (Typ und Einheit) und
  3. hinter `count` noch Platz ist.
* In jedem anderen Fall läuft der Rumpf wie heute: volles Array (`Grow`), Objekte, Arrays und Lambdas, falscher Typ. Dort bleiben Besitz, `Owns.Values`, Ausnahmen und Stacktraces, wie sie sind.
* Wer das Attribut an eine eigene Klasse schreibt, verspricht: für solche Werte tut der Rumpf nichts anderes. Der Compiler prüft Platz, Parameter (Typ der Elemente) und das `[RawList "count"]`, nicht den
  Rumpf.
* Überschreibt eine abgeleitete Klasse `Add`, gilt deren Methode; das Attribut wird nicht geerbt.
* `sync`, `sync global` und zerstörte Listen verhalten sich wie beim Rumpf. Der Debugger springt nicht in ein `Add`, das die Laufzeit erledigt.
* Es braucht eine neue Bytecode-Stufe (14). Erwartet (geschätzt, nicht gemessen): in der VM weniger als die halbe Zeit für `list`, nativ etwa 60 statt 227 Instruktionen je Element.

**Antwort des Besitzers zum Entwurf, 25.12.2026** (wörtlich): **"RawAdd so bauen"**

**Umgesetzt** (25.12.2026), VM und nativ, auch über die Grenzen von Libraries (`static`, `shared`) und Plugins ([SPEC](spec/SPEC.md) 8.5, [Sprachreferenz](language/09-interfaces-and-generics.md#rawadd)):

* Der Compiler setzt vor den Rumpf der Methode und ihrer Spezialisierungen den Opcode `RawAdd` (Stufe 14, [BYTECODE](spec/BYTECODE.md)). Weil er in der Methode steht und nicht am Aufruf, gelten
  Überschreibungen, Interfaces, `any` und Methodenreferenzen von selbst. In der Prelude trägt nur `List.Add` das Attribut.
* Im Zweifel läuft der Rumpf: bei `char`, bei jeder Umwandlung (`2m` in eine Liste von `int:cm`, `int` in `float`), bei `undefined` in `List<defined T>`, an einem Actor, an einem beobachteten Objekt (`probe`), bei einem
  Thread an einem Objekt des Hauptprogramms und bei einem Parameter mit Vorgabewert.
* Fehler: `E3203` bis `E3207` (Platz, doppelt, Argument, Zahl der Parameter, `ref`), `TC067` (kein `[RawList "count"]` in derselben Klasse), `TC068` (Typ des Parameters). `TC068` verlangt auch, dass die Methode
  `undefined` zurückgibt. Das steht nicht im Entwurf, folgt aber aus ihm: der Aufruf hat kein anderes Ergebnis, wenn der Rumpf nicht läuft.
* Gemessen ([BENCHMARKS](BENCHMARKS.md) Teil 9): `list` in der VM ein Drittel der Zeit (2808 -> 915 ms), wie erwartet weniger als die Hälfte. Nativ weniger als geschätzt: 215 statt 227 Instruktionen je Element, nicht
  60 - die 227 waren das ganze Programm samt `foreach` und Wachsen des Arrays, und `Add` für Zahlen war seit Teil 8 schon klein. Strings, `undefined` und `List<byte>` gewinnen nativ ein bis zwei Drittel.

### Nachtrag 25.12.2026 (6): auch das Lesen eines Globals wartet auf `sync global`

**Frage:** Mit GIL (VM) kann ein Thread beim Lesen von Globals den halbfertigen Stand eines laufenden `sync global { }` eines anderen Threads sehen, nativ ohne GIL nicht. Vorschlag: auch das Lesen wartet.

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Ja, genau."**

**Umgesetzt:** Liest ein Fire-Thread ein Global, ein statisches Feld oder ein Objekt oder Array der Globals, während ein anderer Thread in `sync global { }` ist, wartet er bis zu dessen Ende - in der VM
und in nativen Builds mit GIL wie bisher schon nativ ohne GIL, auch in Methoden und Lambdas, die der Thread aufruft. Die eigene Sektion liest sofort. `terminate`, Token und Zeitlimit beenden das Warten.
Programme ohne Threads zahlen nichts. Einzelheiten: [THREADING_DESIGN](spec/THREADING_DESIGN.md) 4.5.

### Nachtrag 25.12.2026 (5): die Einheit eines abgeleiteten Typs kommt vom Wert

**Frage:** `ListOf(u!int)` mit `any u = 3` ergibt eine `List<int:any>`, auch `ListOf(v)` nach `var v = 3`. Ein Parameter `List<int>` lehnt sie ab; eine lokale Variable `List<int>` nimmt sie, auch wenn `5cm`
darin liegt. Erster Vorschlag: überall ablehnen. Zweiter: die deklarierte `List<int>` bestimmt `T`.

**Antworten des Besitzers, 25.12.2026** (wörtlich): **"Zu der Liste mit unbekannter Einheit bin ich mir unsicher. Kannst du mir noch ein beispiel liefern? Zu deinem ersten Beispiel habe ich folgende Gedanken"**

```fire
any u = 3 //"3" hat keine Einheit. Offensichtlich und damit bewiesen.
var l = new List<int>()
l.Add(u) //Sollte funktionieren
u = 5cm
l.Add(u) //*Jetzt* sollte es knallen. Die Liste hat keine Einheit, u aber nicht.
```

und zum zweiten Vorschlag: **"Das fühlt sich gerade wie ein riesen workaround an. Können wir die einheiten nicht herleiten? es ist doch schon alles zur compilezeit bekannt. und dass 3 keine einheit hat, heißt
doch, dass es unitless und nicht any ist.."**

Vorgeschlagen wurde darauf:

* Die Einheit eines abgeleiteten Typarguments kommt immer vom Wert. `int:any` entsteht nur, wo es geschrieben steht.
* Beim Übersetzen merkt sich der Typprüfer bei `var` und `any` die Einheit der letzten Zuweisung: nach `u = 3` ist `u!int` ein `int` ohne Einheit, nach `u = 5cm` ein `int:cm`. Eine falsche Einheit ist dort
  ein Fehler beim Übersetzen.
* Wo der Typprüfer es nicht wissen kann (ein Parameter `any`, ein Wert aus JSON), nimmt `T` zur Laufzeit die Einheit des Werts beim Aufruf.
* Eine so abgeleitete Liste hat eine feste Einheit: nach `var l = ListOf(u!int)` mit `u = 3` wirft `l.Add(5cm)`. Gemischte Einheiten: `ListOf<int:any>(...)`.
* `TC063` fällt weg.

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Ja, so bauen"**

**Umgesetzt** (25.12.2026), VM und nativ, auch über die Grenzen von Libraries (`static`, `shared`) und Plugins ([SPEC](spec/SPEC.md) 3.5, 5.8):

* Beim Übersetzen: der Typprüfer merkt sich bei `var`, bei `any` und bei der Variable eines Musters (`u is of int i`) die Einheit des letzten Werts, bei `any` auch die Art der Zahl. Eine Zuweisung in einem
  Zweig, einer Schleife, einem `try` oder einem Lambda und ein `ref`-Parameter beenden das Wissen; dann prüft die Laufzeit. Eine falsche Einheit meldet wie sonst `TC006`, ein falsches Typargument `TC001` bis
  `TC003`. Wo die Einheit bewiesen ist, fällt die Prüfung zur Laufzeit weg.
* Zur Laufzeit: `SetTypeArgs` sagt, an welchem Argument die Einheit steht (`$=int=1`, Stufe 13 `ValueUnits`, [BYTECODE](spec/BYTECODE.md)): an der Zahl selbst, am Typargument eines Objekts oder am Element eines
  Arrays. Bei mehreren Argumenten entscheidet das erste mit einem Wert. Ohne Wert (`undefined`, ein leeres Array) hat `T` keine Einheit.
* Das Ergebnis wird geprüft, wo ein bestimmter Typ steht und die Einheit nicht bewiesen ist: Variable, Feld, Parameter, `return`, Ergebnis eines Lambdas.
* `List<int>` und `List<int:any>` sind verschiedene Typen: `List<int:any> l = ListOf(u!int)` ist `TC001`, richtig ist `ListOf<int:any>(...)`.
* JSON liest ein Typargument mit Einheit (`Box<int:cm>`); vorher war das ein Fehler. `TC063` gibt es nicht mehr, die Nummer bleibt frei.

Fälle: `native/6140` bis `6148`, `types/6140`, `linkage/inferred-units`.

**Frage dazu** (25.12.2026): Bei `texte.Select(s => s.ToInt())` gibt es beim Aufruf von `Select` noch keinen Wert, `T` war danach ohne Einheit und `"3cm"` warf beim Durchlaufen. Vorschlag: beliebige Einheit,
jeder Wert behält seine.

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Das soll schon durch die Definition gelöst sein. "str.ToInt()" kann die Einheit nie kennen, daher gibt es "irgendeine" Einheit zurück. Der Methodekopf
müsste also "public int:any ToInt()" sein. Select sollte grob "Treturn Select(Treturn lambda<T> selector)" sein, also ist Treturn bewiesen int:any. Irre ich mich? Da ist kein Sonderfall nötig, nur eine
ordentliche Deklaration und geradliniges Verhalten."**

Die Köpfe sind schon so. Der Typprüfer unterscheidet aber ein geschriebenes `int:any` nicht von "Einheit unbekannt" und fragt den Wert. Es gilt: ein geschriebenes `int:any` (Ergebnis, Variable, Feld,
Parameter) ist ein bewiesener Typ, `T` ist dann `int:any`. Nur wo der Typ die Einheit offen lässt (`u!int` mit einem unbekannten `any`), entscheidet der Wert.

Geklärt dazu: ein geschriebenes Typargument ist eine Deklaration. `Map<int:cm>("3cm", s => s.ToInt())` übersetzt, das Ergebnis wird bei der Ausführung geprüft.

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Das klingt gut. Bei der Ausführung wird dann geprüft, ob der return-typ des lambdas zu dem explizit deklarierten typargument "int:cm" passt."**

**Umgesetzt** (25.12.2026), VM und nativ, auch über die Grenzen von Libraries und Plugins ([SPEC](spec/SPEC.md) 3.5, 5.8):

* Ein geschriebenes `int:any` bleibt der Typ des Ausdrucks, auch nach `var v = "3cm".ToInt()` und in einem Array oder einer Liste. `texte.Select(s => s.ToInt()).ToList()` ist eine `List<int:any>`, jeder Wert
  behält seine Einheit; in eine `List<int>` oder `List<int:cm>` geht sie nicht (`TC001`).
* Das Ergebnis eines Lambdas, dessen Einheit der Typprüfer nicht kennt (`(any x) => x!int`), ist ebenfalls `int:any`.
* Mit `Map<int:cm>` bleibt `3cm`, `3m` wird `300cm`, eine andere Dimension wirft. Ein Lambda mit bekannter falscher Einheit (`=> 3kg`) bleibt `TC006`.
* An den Köpfen im Prelude und in den Packages war nichts zu ändern.

Ältere Lücken, die denselben Regeln widersprachen, sind geschlossen: `int a[] : any = [2cm]` behält die Einheiten; `ListOf([u!int])` ist eine `List<int:cm[]>`; JSON prüft die gelesene Einheit wie eine
Zuweisung; der Aufruf eines `List<int> lambda<any>` prüft das Ergebnis gegen den ganzen Typ, außer der Typprüfer hat es bewiesen (SPEC 4.3).

Fälle: `native/6160` bis `6167`, `types/6150`, `linkage/inferred-units`.

### Nachtrag 25.12.2026 (4): `try sync`, die Einheit eines Lambda-Ergebnisses

**Frage:** `try sync` wartet heute wie `sync`, das Handbuch sagt "wartet nicht". Das Hauptprogramm lässt einen anderen Thread nativ nur an einem sicheren Punkt schreiben. Vorschlag: `false` nur, wenn ein
anderer Thread das Original gerade benutzt oder schon darauf wartet; sonst wartet `try sync` kurz bis zum nächsten sicheren Punkt.
Und: `int lambda<int> k = (int x) => { return 3m }` übersetzt ohne Meldung und wirft erst beim Aufruf. Vorschlag: ein Fehler beim Übersetzen, wo die Einheit bekannt ist.

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Die ersten beiden kannst du gerne so bauen. Würde try sync immer false liefern, wenn der zielthread nicht an einem sicheren punkt ist, wäre es ja fast
unmöglich, überhaupt so einen Punkt zu erwischen."**

**Umgesetzt:** `try sync x` und `try sync flat x` liefern `false` nur, wenn ein anderer Thread beim Besitzer des Originals gerade schreibt (`sync`, `sync global { }`, ein Global) oder schon darauf wartet;
sonst warten sie wie `sync` auf den nächsten sicheren Punkt und schreiben. Prüfen und Nehmen ist ein Schritt; ist das Original weg, bleibt es bei `undefined`. Das gilt in der VM und nativ, mit und ohne
GIL (THREADING_DESIGN 4.5). Ein Lambda, das dort steht, wo sein Typ steht, und eine bekannte Einheit liefert, die der Typ nicht nimmt, ist der Fehler `TC006`, auch im laxen Modus: in einer Deklaration,
einem Argument, einem Feld, einem `return` und einem Array-Literal. Eine unbekannte Einheit prüft weiter der Aufruf. In den Projekten des Repositorys gab es keinen Fund.

**Zwei Lücken dazu** (25.12.2026): Mit GIL (VM) schreibt `sync` auch dann sofort, wenn ein anderer Thread in einem `sync global { }` steckt; nativ wartet es. Vorschlag: überall warten. Und ein Lambda, das
über `any` in ein `T lambda<int>` einer `Box<int:s>` kam, liefert unbemerkt `3m`. Vorschlag: der Aufruf wirft, wie bei `int lambda<int>`.

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Ja, schließe die lücken bitte."**

**Umgesetzt (`sync`):** `sync` und `sync flat` sind auch mit GIL eine Sektion des Threads, dem das Original gehört: sie warten, bis ein anderer Thread sein `sync global { }` oder sein `sync` beendet hat,
und schreiben am nächsten sicheren Punkt des Besitzers (THREADING_DESIGN 4.5). In der eigenen Sektion wartet ein Thread nicht auf sich selbst. `terminate`, ein abgebrochenes Token und ein Zeitlimit
beenden das Warten, auch ohne GIL; vorher taten sie das nicht. Das Schreiben eines Globals und Aufrufe von Aktoren hatten die Lücke nicht: sie sind schon immer Sektionen oder Nachrichten.

**Umgesetzt (Lambdas):** der Aufruf eines Lambdas, dessen Ergebnis `T` ist, prüft das Ergebnis gegen das, wofür `T` steht: bei `Box<int:s>` wird `1min` zu `60s`, `3m` wirft die `UnitMismatchException`, auch in
der generischen Klasse selbst und bei einem Parameter `T lambda<int>` ([SPEC](spec/SPEC.md) 4.3). VM und nativ gleich. Fall: `native/6146`.

### Nachtrag 25.12.2026 (3): `[RawList]` - `foreach` liest das Array einer Kollektion direkt

**Wunsch des Besitzers, 25.12.2026** (wörtlich): **"Starte nach Runde 1 direkt mit Runde 2. Eine Idee zu R2: Wir führen ein [RawList]-Attribut ein, dass wir in kollektionen an das rohe
array legen können, wenn sie beim foreach genauso optimiert werden sollen"**

Vorgeschlagen wurden die Regeln unten.

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Ja, so bauen."**

```fire
class List<T> : IEnumerable<T> {
    [RawList "count"] private T items[]      // die ersten `count` Elemente
    private defined int count
}
class Buffer : IEnumerable<int> {
    [RawList] private defined int data[]     // ohne Namen: alle Elemente (`length`)
}
```

* `foreach` über ein Array und über eine Klasse mit `[RawList]` ist eine Schleife über den Index, ohne Enumerator und ohne Aufruf je Element.
* Die Anzahl wird wie bisher einmal am Anfang gelesen. Das Array wird je Element über das Feld gelesen: eine Kollektion, die in der Schleife wächst und ihr Array ersetzt, bleibt gültig.
* Das Attribut ist ein Versprechen der Klasse: `GetEnumerator` liefert dieselben Elemente in derselben Reihenfolge. Es bleibt nötig, für `any`, linq und Interfaces.
* Eine Unterklasse, die `GetEnumerator` oder `operator[]` überschreibt, geht zur Laufzeit den alten Weg.
* Das Attribut steht an einem Array-Feld, höchstens einem je Klasse, der Elementtyp ist der von `IEnumerable<T>`; der Name ist ein Feld `defined int` derselben Klasse. Alles andere ist ein Fehler
  beim Übersetzen.

**Umgesetzt** (25.12.2026), VM und nativ ([SPEC](spec/SPEC.md) 8.5): drei Opcodes der Stufe 13 (`ForeachBegin`, `ForeachNext`, `ForeachItem`, [BYTECODE](spec/BYTECODE.md)). Fehler: `E3199` bis `E3202` (Platz,
Argument), `TC064` (zwei je Klasse), `TC065` (Elementtyp, kein `IEnumerable<T>`), `TC066` (Feld der Anzahl). `List<T>` trägt das Attribut; keine andere Klasse des Prelude und der Packages erfüllt
das Versprechen (`Dictionary` und `HashSet` haben Lücken, `Query`, `Reader`, `Channel` und `LineReader` haben kein Array). Den alten Weg gehen auch: ein Objekt ohne lebendes Array, ein Actor und ein
Objekt des Hauptprogramms in einem Thread außerhalb einer Sektion (dort läuft jede Methode im Hauptprogramm). Der `linkage` ändert nichts, auch über die Grenzen von Bibliotheken und Plugins
(`linkage/foreach-rawlist`): die Felder einer Klasse liegen für jedes Modul gleich; ob eine abgeleitete Klasse einen eigenen `GetEnumerator` oder `operator[]` hat, sagt ihr Deskriptor. Eine
Kollektion, die in der Schleife kürzer wird, verhält sich wie vorher. Messwerte: [BENCHMARKS](BENCHMARKS.md) Teil 7.

### Nachtrag 25.12.2026 (2): ein Kind füllt seinen Container, Schalter im Markup

**Wunsch des Besitzers, 25.12.2026** (wörtlich): **"Ich habe noch etwas zu fxml: Und zwar wäre es schön, wenn man in dem Fall, dass ein Container nur ein Child enthält, dieses einfach
füllend docken kann. Mein gedanke: Wenn der Container im absoluten Modus arbeitet (left, top, width, height des elements respektieren), respektiert es trotzdem, wenn HorizontalAlign
oder VerticalAlign auf "Stretch" oder "Fill" gesetzt sind. Je nach dem wie das wording aktuell ist. Es geht nur drum, dass du verstehst was ich meine. Ist eine der beiden Properties so
gesetzt, wird das Element auf der Achse gestreckt, Left bzw Top werden in dem Fall ignoriert, 0 wird genommen. Als abkürzung gibt es eine Property, die wir zb "Dock" nennen können. Sie
ist bool und hat nur einen Zweck: Erhält der Setter "true" als value, setzt er halign und valign auf stretch. Außerdem wäre schön, wenn wir anbieten, bei bool-Properties im fxml den
Wert zu sparen, um genau solche "Schalter" zu ermöglichen. Nenne ich nur den Namen der Property (zb "<Button Dock>"), oder mit vorangestelltem "!" (zb "<Button !Dock>"), wird die
Property auf true bzw false gesetzt."**

Die Property heißt `Docked`: `Element.Dock` ist schon die Seite in einem `DockPanel` (`DockPanel.Dock="Top"`).
Vorgeschlagen dazu: auf der gestreckten Achse zählen auch `Width`/`Height` nicht (Ränder, Mindest- und Höchstgrößen schon); `Docked` auf `false` setzt beide Ausrichtungen
auf den Standard zurück, wenn beide auf `Fill` stehen.

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Das machen wir so, wie du vorschlägst. Das ist gut so. Auch der Name "Docked""**

**Umgesetzt** (25.12.2026): `Fill` streckt in `Panel`, `Canvas` und im Fenster über den ganzen Container; `Left`/`Top` und `Width`/`Height` dieser Achse zählen dann nicht, `Margin` und die
Grenzen schon ([Filling a Panel or Canvas](ui/containers.md#filling-a-panel-or-canvas)). `Docked` setzt beide Achsen. [Schalter](ui/markup.md#switches) gehen für jede
`bool`-Property; `forge format`, `forge serve` und der Designer von spark verstehen sie.

**Frage:** Soll `Docked` auch in `Border`, `Grid` und den übrigen Containern immer ganz füllen, auch wenn das Element eine eigene Größe hat (ein Button 90 x 26)?

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Docked und Fill sollen auch im Border funktionieren (füllen dann den border. Der border selbst ändert sich natürlich nicht). Im
Grid auch, da ist das zielrechteck allerdings die tabellenzelle (oder der verbund)"**, und dazu: **"In den übrigen containern soll das natürlich analog dazu funktionieren"**

**Umgesetzt** (25.12.2026): ein gesetztes `Fill` gewinnt in jedem Container gegen die eigene Größe. In der Laufrichtung eines `StackPanel` teilen sich die Elemente mit `Fill` den freien Platz,
zusätzlich zur eigenen Größe. Wo ein Container das Element nur so groß macht, wie es selbst sein will (`WrapPanel` in Laufrichtung, die Tiefe einer Seite im `DockPanel`), bleibt es dabei.

### Nachtrag 25.12.2026: `.fxml` in `wwwroot`, `ToFloat`, `try delete this`, `ref` invariant, `ref` über eine Threadgrenze

**(1) Frage:** Soll eine `.fxml`-Datei in `wwwroot` ohne eigene Klasse eine Seite sein? (Empfehlung: nein, `[Page]` ohne Pfad reicht.)

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Nein, da sinnlos."**

**(2) Frage:** Soll `"1e999".ToFloat()` ein Fehler sein wie bei `float.Parse`? (Empfehlung: ja.)

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Das sollte identisch funktionieren. Vielleicht rufen wir darin einfach "return float.Parse(this)" auf?"**

**Rückfrage:** `ToFloat` und `ToInt` lesen auch eine Einheit (`"5mm"`), `float.Parse` und `int.Parse` bisher nicht. Sollen die beiden sie auch lesen?

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Zum Parse: Ja, beide sollen unbedingt Einheiten lesen."**

**Umgesetzt** (25.12.2026): `ToInt()`, `ToFloat()`, `TryToInt()` und `TryToFloat()` rufen `int.Parse(this)`, `float.Parse(this)` und die beiden `TryParse` auf; diese lesen die Einheit hinter der Zahl und
geben sie mit zurück (`defined int : any`, `defined float : any`). `"1e999".ToFloat()` ist ein Fehler. `word` hat keine Einheit und liest keine ([SPEC](spec/SPEC.md) 8.12).

**(3) Frage:** `try delete this` löscht auch ein frisches Objekt, das noch in einer Kette gebraucht wird (`a().B().C()`). (Empfehlung: bei der einen Regel bleiben.)

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Das ist zwar so, aber in dem Fall wahrscheinlich erwartbar. [...] Ich kann mir nicht viele Fälle vorstellen, in denen man überhaupt
"destroy this" benutzen würde. Aber wenn, dann ist der Fall wahrscheinlich absehbar, wie der oben genannte."**

Stand: bleibt, wie es gebaut ist.

**(4) Das Repository einmal formatieren** - Antwort des Besitzers, 25.12.2026 (wörtlich): **"Formatieren tun wir im anschluss. Ich hab noch ein-zwei Punkte."**

**(5) Frage:** Eine Methode mit `ref any x` (oder `ref x` ohne Typ) kann einen Text in eine `int`-Variable schreiben. (Empfehlung: ein Compilerfehler, an `ref any` passen nur
`any`-Variablen.)

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Das wollte ich beim Lesen des Codes auch direkt vorschlagen. ref eröffnet den Weg zurück, und damit *muss* die quelle any halten
können. Das ist bei den Objekten natürlich dasselbe. Da das bei ref in beide Richtungen gilt, ist invarianz unerlässlich, soweit ich das sehe. Und call-site variance machen wir
(noch) nicht"**

**Umgesetzt** (25.12.2026): `ref` ist überall invariant, auch bei Klassen (an `ref Animal` passt keine `Dog`-Variable), bei Typargumenten und bei `defined` in beiden Richtungen; `TC002`, auch in `lax`. Ein `ref T`
nimmt genau den Typ der Variable: `Swap<T>(ref T a, ref T b)`. Eine `any`-Variable an `ref int` wird wie bisher beim Aufruf geprüft. Eine Property an `ref` meldet jetzt der Typprüfer statt der Laufzeit
([SPEC](spec/SPEC.md) 5.4.2).

**Umgesetzt**, zweiter Teil (25.12.2026): auch die Wahl der Überladung zur Laufzeit achtet auf `ref` ([SPEC](spec/SPEC.md) 5.4.3, "`ref` parameters"). Eine Überladung mit `ref` ist nur für eine Variable Kandidat, die
genau mit dem Typ des Parameters deklariert ist: `I(ref int)` neben `I(string)` nimmt für eine `string`-Variable `I(string)`, und `H(ref string, string)` schreibt keinen Text mehr in eine `int`-Variable, wenn das zweite
Argument `any` ist. Die Adresse trägt dafür den deklarierten Typ ihrer Variable (`OverloadHint` `\x03`, Feature-Stufe 12 `RefOverloads`, kein neuer Opcode) - nur bei Aufrufen, deren Name Überladungen mit `ref` hat. Eine
`any`-Variable entscheidet weiter nach ihrem Wert. `F(ref int)`, `F(int)` und `F(ref string)` sind damit Überladungen und kein `E4000` mehr (`F(ref any)` neben `F(any)` bleibt es). Fälle: `native/5962`-`5965`, `types/3404`, `types/3405`.
Eine **einzelne** Methode `M(ref string x)`, aufgerufen über einen Empfänger unbekannten Typs mit einer `int`-Variable, ist seit 25.12.2026 auch eine `ArgumentException`, die Variable
bleibt, wie sie war: `ref` ist genau der Typ. Dafür trägt die Adresse ihren Typ auch bei Aufrufen, deren Methode der Compiler nicht kennt und deren Name irgendwo einen `ref`-Parameter hat
(auch ein Lambda in einer `any`-Variable); verglichen wird beim Eintritt in die Methode. Bei `ref T` gilt, wofür `T` im Objekt oder Aufruf steht; verglichen werden Art, Klasse und ob es ein
Array ist, nicht Breite, Einheit und Typargumente. Benannte Argumente wählen über `any` dieselbe Überladung wie bei einem bekannten Empfänger, und ein `ref`-Parameter wird nach
dem Namen gefunden, nicht nach der Stelle. Offen: mit `--linkage static`/`shared` kann der Code einer Library
ein Objekt einer Klasse, die sie nicht kennt, nicht mit benannten Argumenten aufrufen (eine `ArgumentException` sagt es) - die Methodentabellen zur Laufzeit haben keine Parameternamen.
Fälle: `native/5966`-`5970`, `linkage/generic-overloads`.

**(6) Frage:** `actor.Add(i)` mit einem `ref`-Parameter ohne `await`: der Actor kann schreiben, wenn es die Variable nicht mehr gibt. (Empfehlung: ein Compilerfehler, wo es erkennbar
ist, sonst eine Exception.)

**Antwort des Besitzers, 25.12.2026** (wörtlich): **"Ich würde mir die Laufzeitprüfungen vielleicht sparen. Wer das macht, sollte genau wissen, dass er mit dem Feuer spielt. Wir werfen
zur Compilezeit, soweit wir das absehen können. An jeder Stelle, an der ein Wert vermutlich (aber nicht sicher) über eine Threadgrenze geht, erzeugen wir eine Warnung. Bspw
ref-Parameter, die in actors definiert werden, sollten verwarnt werden."**

**Umgesetzt** (25.12.2026), ohne Laufzeitprüfung: `TC061` (Fehler) für den Aufruf einer Actor-Methode mit `ref`-Parameter ohne `await`; `TC062` (Warnung, mit `#nowarn` abschaltbar) an der Deklaration in einer
öffentlichen Methode eines Actors, an einer Methodenreferenz darauf, an einem Lambda mit `ref` und `on actor`, am eigenen Aufruf ohne `await` mit einer lokalen Variable (`this.Add(i)` ist auch eine Nachricht), an
`await ... until ...` und an `fire Add(i)` (der Thread schreibt nur in seine Kopie). Dabei behoben: `await Add(i)` ohne `this.` wartete im Actor nicht ([SPEC](spec/SPEC.md) 5.4.2).

### Nachtrag 24.12.2026: Reihenfolge der offenen Punkte, `try delete x`

**Frage:** was von der Liste der offenen Punkte zuerst? Schon entschieden und nicht gebaut: (1) `int.Parse`/`TryParse`, (2) statische und normale Methode gleichen
Namens melden, (3) `#nowarn` im Skript und im Projekt, (4) Formatierer, (5) Bis Cursor ausführen, (6) Publish-Skript. Sprache: unveränderliche Typen, `try delete x`,
Lambda-Typen mit `ref`-Parametern, `List<defined int[]>`, Methodenreferenzen auf Zahlen, `char` und `bool`, die Reste bei `where`. Dazu Kleinigkeiten in spark.

**Antwort des Besitzers, 24.12.2026** (wörtlich): **"Mir sind zuerst die 5 ersten Punkte aus "Schon entschieden" und die teile der Sprache wichtig. Unveränderliche
Typen würde ich erstmal weiter nach hinten schieben, aber try delete soll schonmal rein. Genauso die anderen 4 Sprachpunkte. Außerdem würde ich begrüßen, wenn wir
parallel die Kleinigkeiten aus spark angehen."**

Stand: in Arbeit. (2) war schon gebaut (`E4076`, auch über Basisklassen), nur die Roadmap sagte es nicht.

**Umgesetzt** (26.12.2026): [TYPED_CODEGEN](spec/TYPED_CODEGEN.md), Pakete G und F: `foreach` über eine Liste, deren Klasse der Generator kennt, zählt ohne Enumerator, und kleine Funktionen
haben ihren Trace-Frame nur dort, wo etwas werfen kann (beides in Programmen ohne Threads; eigene kleine Programme -1 bis -39 % Instruktionen, ein Suchbaum 0 %). Paket E (zweiter Eingang) ist gemessen und nicht gebaut.

**Umgesetzt** (24.12.2026), (3): `#nowarn TC022, E6004` in einer Datei und `"noWarn"` in den Einstellungen eines Projekts ([Switching warnings off](tools/warnings.md)); ein Fehler bleibt ein
Fehler, ein Code ohne Warnung meldet `E2025`.

**Umgesetzt** (24.12.2026), (4): `forge format`, die Anfrage `format` von `forge serve` und *Edit > Format Document* / *Format Selection* in spark ([Formatting code](tools/formatter.md)). Die Dateien des
Repositorys sind nicht umformatiert.

**Umgesetzt** (26.12.2026): das Repository ist formatiert, `.fire` und `.fxml` (16 Dateien waren es noch nicht). Unverändert bleiben die Dateien unter `tests/` (die Schreibweise eines Falls kann
der Test sein) und die Vorlagen mit Platzhaltern wie `$name$` im Code (kein gültiger Quelltext).

**Umgesetzt (5), 24.12.2026:** *Run > Run to Cursor*, Strg+F10, auch im Kontextmenü des Code-Editors ([spark](tools/spark.md#run-to-cursor)); das Debug-Protokoll hat dafür
die Option `near`. **Kleinigkeiten in spark:** eine gelöschte Solution wird geschlossen; `diagnose` fragt die gemerkten Analysen ab; die Überschrift des Panels Laufzeit
bricht um; der Text der Willkommensseite; "..." an jedem Eintrag des Explorer-Menüs, der erst fragt; *Eigenschaften* der Solution; *Neues Projekt* auf einem Ordner der Solution
schlägt ihn vor; die Kopien für `--overlay` gehen mit dem Ende des Builds.

**Umgesetzt** (26.12.2026), spark im Leerlauf: ein Fenster, in dem nichts geschieht, wartet bis zu 100 ms auf das nächste Ereignis statt 60-mal in der Sekunde nachzusehen, und ein Bild ohne
Änderung wird nicht mehr kopiert ([A window at rest](ui/windows.md#a-window-at-rest)). Für eigene Programme ist das Warten aus (`ui.IdleRest`).

**Besitzer, 24.12.2026** (wörtlich): **"Soweit ich mich erinnere, sind aus http.pages die fxml-pages noch offen. Kannst du die auch noch parallel einreihen? Wichtig ist
nur, dass wir nur testen, was wirklich getestet werden muss. Die komplette suite dauert für viele kleinigkeiten unverhältnismäßig lang. Nachdem die Sprachänderungen aus
den ersten beiden kategorien durch sind, sollten wir natürlich einmal voll testen."**

Stand: eingereiht. Der Grundstock der FXML-Seiten ist gebaut ([HTTP](networking/http.md)); es fehlen Elemente, Zeigerereignisse, das Wiederverbinden und Seiten aus `wwwroot`.

Umgesetzt (http.pages): die Elemente von `ui` als HTML (was keines hat, malt die UI-Bibliothek als Bild), Zeigerereignisse, Knöpfe in Listenzeilen, Dialoge, Pfade mit Teilen
(`/user/{id}`) und nach dem Klassennamen, Titel und Wechsel der Seite, helles und dunkles Aussehen, das Wiederverbinden (30 Sekunden, einstellbar);
[HTTP](networking/http.md), Beispiel `samples/Network and Devices/Pages`. Nicht gebaut: eine `.fxml`-Datei in `wwwroot` ohne eigene Klasse - dafür müsste der Compiler den Ordner
einsammeln. Offen ist, ob das gewünscht ist (Vorschlag: nein, `[Page]` ohne Pfad reicht).

**Zu `try delete x`** (früher D2, offen): der Vorschlag des Besitzers: `try delete x` versucht, den Inhalt des Bezeichners zu löschen; ist er kein Objekt oder
`undefined`, gibt es `false`, sonst `true`. **Frage:** löscht es jedes Objekt wie `delete`, oder nur, was dem Aufrufer gehört? (Empfehlung war: wie `delete`.)

**Antwort des Besitzers, 24.12.2026** (wörtlich): **"ich würde es eher analog zu den anderen ownership-methoden halten. Das heißt, dass try delete nur löscht, was dem
aufrufer gehört."**

Stand: gebaut. Gehört das Objekt jemand anderem, gibt es `false` und nichts geschieht; `delete x` bleibt, wie es ist.

**Wer der Aufrufer ist, Besitzer, 24.12.2026** (wörtlich): **"Wenn ich in einer instanzmethode bin, ist der aufrufer in jedem Fall sowohl der lokale Scope, als auch die
Objektinstanz. Das sollte vielleicht nochmal klar gesagt sein. Danach sollen sich auch try take und co richten"** Und: **""is from this" fragt natürlich nur die instanz ab,
nicht den lokalen scope."**

Stand: `try take x` und `try x.TakeTo` halten sich schon daran (SPEC 2.2), bis auf einen Fehler im nativen Code: in einem Lambda mit `on this` zählte die Instanz nicht
(VM: ja) - mit `try delete` behoben.

Umgesetzt (24.12.2026): `int.Parse`/`TryParse` (auch `float`, `word`; SPEC 8.12), `try delete x` (SPEC 2.5; es löscht, was dem Aufrufer gehört, nach derselben Regel wie `try take x` und `try x.TakeTo` - die Regel steht jetzt an
einer Stelle, SPEC 2.2 "What belongs to the caller"), Methodenreferenzen auf Zahlen, `char`, `bool`, Enum-Werten und `word` (SPEC 4.2.2).

**Umgesetzt: `List<defined int[]>`** (24.12.2026, [DEFINED_TYPE_ARGUMENTS](spec/DEFINED_TYPE_ARGUMENTS.md) 1a): ein `defined`-Array in jedem Typargument, VM und
nativ, mit den Regeln eines Parameters `defined int p[]`. Dabei festgelegt: nur ein Rang (`defined int[][]` bleibt ein Fehler), ein `int[][]` ist kein
`IEnumerable<defined int[]>`, aus Werten gefundene Typargumente bleiben ohne `defined`.

**Umgesetzt: die Reste bei `where`** (24.12.2026, [CONSTRAINTS](spec/CONSTRAINTS.md)): ein Typparameter, der nur in einem Lambda-Typ (`R lambda<T> f`) oder tiefer in
einem Typargument (`List<List<T>> l`) steht, wird zur Laufzeit geprüft und verlangt für ein `any` die Umwandlung (`TC002`); ein direkter Aufruf, bei dem kein Parameter
`T` zeigt, sagt es ebenfalls (`TC002`). Was bleibt, steht dort mit dem Grund: für diese Fälle gibt es die Auskunft nicht.

**Umgesetzt: Lambda-Typen mit `ref`-Parametern** (24.12.2026, [SPEC 4.3](spec/SPEC.md#43-lambda-types-with-a-signature)): `undefined lambda<ref int> f = (ref int x) => { x++ }`, der Aufruf
`f(i)` ohne `ref`, dazu Methodenreferenzen auf Methoden mit `ref`-Parametern, VM und nativ. Dabei festgelegt (vorsichtig, vom Besitzer noch nicht bestätigt): `ref` steht auf beiden
Seiten mit demselben Typ, auch `ref any` und `ref int` passen nicht zueinander; ein Lambda ohne Typen schreibt `ref` (`(ref x) => ...`), sonst `TC002`. Eine
Methodenreferenz ruft nativ jetzt überall genau ihre Überladung, auch auf einem fire-Thread und neben Reflection (Roadmap 4.2).

**Umgesetzt: Arrays in Typargumenten zur Laufzeit** (24.12.2026, [SPEC 8.4.2](spec/SPEC.md), [TYPING 3.4](spec/TYPING.md)): `Rows<T>(List<T> l[])` nimmt ein
`List<Dog>[]`, und ein `List<Dog[]>` oder `Dog[][]` ist ein `IEnumerable<IEnumerable<Animal>>`. Der Typprüfer ließ beides schon zu, VM und nativer Code lehnten es ab.
Falsche Elementtypen werden weiter abgelehnt, `generic List a[]` bleibt, wie es war. Seit 25.12.2026 auch: `new List<T[]>()` in einer generischen Klasse oder Methode macht
eine Liste von dem, wofür `T` steht (vorher eine `List<any>`); `undefined lambda<T> l[]` nimmt ein Array getypter Lambdas; JSON liest
Felder wie `List<T>`, `List<T> F[]` und `Dictionary<string, List<T>>`, auch geerbte; der Typprüfer lehnt eine `List<int[8][]>` für `List<T[]>` mit `T` = `int` ab, wie die
Laufzeit. Ebenfalls seit 25.12.2026: `undefined lambda<T>` als Typargument und als Element eines Arrays ist zur Laufzeit der Lambda-Typ, für den `T` steht
(`new List<undefined lambda<T>>()` ist eine `List<undefined lambda<Dog>>`; ist `T` `any` oder nicht bekannt, zählt die Zahl der Parameter), und `T a[][]` und `List<T> l[][]` werden
geprüft (nicht bei `T` = `any`, `byte`, `word` oder nicht bekannt, und nicht in statischem Code einer generischen Klasse). Die Länge eines Texts oder Arrays hat für den Typprüfer
keine Einheit: `L("a".length)` mit `L<T>(T x)` ist `L<int>`, wie zur Laufzeit; `int:cm a = "abc".length` ist jetzt schon beim Prüfen `TC006`.

**Umgesetzt** (26.12.2026), Funde: was `resume` einer Division durch null oder einem Zugriff neben einem typisierten Array gibt, wird gegen den Typ der Stelle geprüft, in VM und nativ gleich
([SPEC](spec/SPEC.md) 7.5; passt es nicht, ist es dieselbe Ausnahme am selben Ort, danach 0 oder `undefined`). Ein `resume` nach einem Fehler der Laufzeit beendet die VM nicht mehr still. Lambdas in
einem Array-Literal nehmen ihre Typen aus der Deklaration.

**Frage** (26.12.2026): Soll der Wert von `resume` an allen Stellen gegen den Typ geprüft werden - auch bei `throw` als Ausdruck, Aufrufen, Textzugriffen, fehlgeschlagenen Casts und
Feldzugriffen auf `undefined` oder ein zerstörtes Objekt? **Antwort des Besitzers, 26.12.2026** (wörtlich): **"Überall prüfen"** Passt der Wert nicht, gilt dasselbe wie bei der Division:
dieselbe Ausnahme am selben Ort, danach 0 oder `undefined`. **Umgesetzt** (26.12.2026), in VM und nativ gleich ([SPEC](spec/SPEC.md) 7.5). Die Prüfung gehört zum `resume`:
sie läuft nur, wenn eine Ausnahme fortgesetzt wurde, an der Stelle, die geworfen hat. Der Code, der ohne Ausnahme läuft, ist derselbe wie ohne sie; ein Programm ohne `resume` enthält nichts davon
([BYTECODE](spec/BYTECODE.md#die-stellen-für-resume)). Ein fehlgeschlagener Cast gibt jetzt den Wert von `resume` statt des alten Werts, eine fehlgeschlagene Prüfung einer Deklaration
`undefined` (oder 0) statt des Werts, der nicht passt; ein Feld behält, was es hatte. Ein `new int[-1]`, das zweimal nichts Passendes bekommt, ist ein leeres Array.

**Frage** (26.12.2026): Soll bei einer gescheiterten Deklaration (`int q = x` mit einem Text in `x`) der Wert von `resume` in die Variable, wenn er passt? Heute wird `q` `undefined` oder 0.
**Antwort des Besitzers, 26.12.2026** (wörtlich): **"Ja, wenn er passt, soll er in die Variable. wir befolgen die regeln eines scheidenden casts. objekte werden normal gecastet"** - gelesen als
"schneidender Cast": Zahlen gehen hinein wie mit `wert$typ` (`300` in ein `byte` ist 44, `2.6` in ein `int` ist 2), Objekte wie mit `wert!typ`. **Umgesetzt** (27.12.2026), in VM und nativ gleich ([SPEC](spec/SPEC.md) 7.5).

**Frage** (26.12.2026): Soll die Cast-Regel für alle Stellen gelten, an denen `resume` weitermacht (Aufrufe, Array-Zugriffe, `throw` als Ausdruck, ...), nicht nur für Deklarationen?
**Antwort des Besitzers, 26.12.2026** (wörtlich): **"Überall dieselbe Regel"** **Umgesetzt** (27.12.2026): eine Funktion je Typ für alle Stellen
([BYTECODE](spec/BYTECODE.md#die-stellen-für-resume)), nur nach einem `resume` gerufen. Eine Zahl an einer Stelle vom Typ `string` wird damit abgelehnt und nicht mehr zu ihrem Text.

**Umgesetzt** (27.12.2026): ein Name, den ein Lambda oder ein `fire`-Block selbst erklärt, folgt den Blöcken: von seiner Deklaration bis zum Ende ihres Blocks fängt er nichts ein, davor und in
anderen Blöcken ist die Variable außen gemeint ([SPEC 4.2.1](spec/SPEC.md)).

### Nachtrag 24.12.2026: Skalierbare Pixelschrift und das Paket `units.electrical`

**Wunsch des Besitzers, 24.12.2026** (wörtlich): **"Können wir die Pixelschrift schnell skalierbar machen? Also nearest neighbor, vielleicht leicht abgewandelt, um die
wichtigsten zeilen der schrift immer zu zeigen."** Und: **"Können wir elektrische Einheiten in einem extra package halten? zb "units.electrical", was dann auch von gpio
importiert werden könnte."**

Stand: beides umgesetzt. Die eingebauten Schriften haben jede Größe ([Fonts](graphics/fonts.md#the-bitmap-fonts-in-other-sizes)); welche Zeilen und Spalten doppelt kommen oder
wegfallen, steht je Größe in einer Tabelle, die aus der Schrift berechnet ist. `units.electrical` ([Units](language/05-units.md#the-electrical-units)) erklärt V, A, Ohm, F, H und
Hz, die bisher in `circuits` standen, dazu neu W (V\*A); `dB` bleibt in `circuits`, weil seine Umrechnung jedes Programm mit `gpio` um 6 KB größer machte (die anderen: 0,7 KB); `circuits` und `gpio` importieren es. Damit sind `1kHz` und `1000Hz` mit `gpio` gleich. Folge: ein Programm, das
`gpio` importiert und eine dieser Einheiten selbst erklärt, bekommt E3000 und lässt seine Erklärung weg.

### Nachtrag 24.12.2026: Neues Willkommen-Fenster von spark

**Wunsch des Besitzers, 24.12.2026** (wörtlich, zu einer Skizze): **"Können wir das Willkommen (Neu-/Öffnen)-Fenster so umbauen? Die Icons sind nur hingekritzelt. Das ist
mehr ein Sketch als eine pixelperfekte vorlage. oben der graue bereich ist das hintergrund design von windows. Die letzten 3 icons links sind Neue md, neuer canvas und
samples. Der Titel oben soll je nach tageszeit zufällig aus einem pool gewählt werden: Tagsüber: - Womit soll es losgehen? - Let's a go! - Woingenau!? - Was suchst du? -
Schlürf...ffffrrrp. - Es ist viel zu früh! - Schon wach? Nachts: - Noch wach? - Hey, Nachteule! - Bald wird's wieder hell :) - Noch Kaffee da? - Rote oder blaue Pille? -
\* \*Augen reib\* \* - \* \*schnaaaarrrch\* \*"** Dazu: **"Das soll dann natürlich den bisherigen Willkommen-Dialog ersetzen"** und **"Der bisherigen Dialog kann die letzten
items nicht scrollen. Pack sie hier bitte in eine ScrollView"**

Stand: umgesetzt (`tools/spark/app/Welcome.fire`, `WelcomeTests`), der bisherige Dialog ist entfernt. Selbst gewählt: der Tag geht von 6 bis 22 Uhr, dieselbe Zeile kommt nicht
zweimal hintereinander, die Zeilen sind in alle sechs Sprachen übertragen, die Liste zeigt alle gemerkten Projektmappen und Dateien statt fünf. Das Material von Windows
hinter dem Band ist nur im Code geprüft, nicht auf einem Windows gesehen.

**Nachtrag des Besitzers, 24.12.2026** (wörtlich): **"Der Spruch "Woingenau!?" ist vor allem in der Schreibweise an ein Pokemon angelehnt. Ich weiß nicht, ob du das bei den
Übersetzungen berücksichtigt hast. Das wäre toll. Außerdem würde ich da aus "!?" "?!" machen. Dieser leichte Bruch im lesen ist da gut."** Umgesetzt: "Woingenau?!", auf Englisch,
Spanisch und Polnisch "Wynaut?!" (der Name dort, "why not"), auf Französisch "Qulbutoké?!", auf Russisch "Вайнот?!".

**Nachtrag des Besitzers, 26.12.2026** (wörtlich): **"Dort siehst du im hintergrund auch spark selbst und eure claude-UI. Schau dir mal die Schriftgrößen an. Die Schriften im Dialog sind deutlich größer, und meiner
meinung nach zu groß. Ich glaube, mit 80%, vielleicht 75% kämen wir deutlich besser hin. Außerdem wäre schön wenn das Öffnen-Element am Anfang der Liste auch in der ScrollView ist. Die Begrüßung oben würde ich auch
etwas kleiner machen und den bereich entsprechend anpassen. Ich denke, auch da sind ca 80% nicht schlecht. Bei den letzten Projekten könnte auch folgendes klappen: Das Element wird zweizeilig. Projektname oben (90%
größe), pfad unten (weiterhin grau, nur ~70% größe). Richtig cool wäre, wenn neben der Begrüßung eine kleine Animation wäre. Sowas wie eine zündelnde flamme, oder eine, von der funken fliegen. Aber nur, wenn sich das
halbwegs dezent einbauen lässt."** Umgesetzt: Begrüßung 27 statt 34, Band 74 statt 92 hoch, Projektname 16 und Pfad 13 statt 18, Knöpfe 15. "Öffnen" scrollt mit. Die Flamme (`WelcomeFlame`) hat die Farben und die Pixel des
Symbols und etwa elf Bilder in der Sekunde. Selbst gewählt: das Fenster ist mit den kleineren Schriften 860 statt 900 breit und 34 niedriger.
Danach (wörtlich): **"Tue die animation bitte nach links, sonst ist alles super :)"** Die Flamme steht vor der Begrüßung.

### Nachtrag 24.12.2026: SoftPWM im Paket `gpio`

**Wunsch des Besitzers, 24.12.2026** (wörtlich): **"Kannst du ein konzept erstellen, wie wir da pwm rein bekommen? Es wäre schön, wenn man eine SoftPWM
hätte. Hardware ist meistens zu eingeschränkt. Der Gedanke ist, dass man dem Eingang einfach einen Wert (int oder float) zuweist, und der in ein Verhältnis
übersetzt wird. Die PWM-Frequenz müsste für das gpio device oder globaler anpassbar sein."**

Stand: das Konzept ist [GPIO_PWM](spec/GPIO_PWM.md), nichts gebaut. **Fragen:** (1) Der Bereich eines `int`: 0 bis 255 (Empfehlung) oder 0 bis 100?
(2) Entscheidet bei `Value` der Typ, obwohl `1` dann 1/255 und `1.0` voll an ist? Empfehlung: ja, daneben `Duty` nur als Anteil. (3) Werte außerhalb des
Bereichs begrenzen (Empfehlung) oder werfen? (4) 200 Hz als Anfangswert der Frequenz (Empfehlung)?

**Antwort des Besitzers, 24.12.2026** (wörtlich): **"Mache das gerne, wie du empfiehlst. Ich habe tatsächlich schon ein fire-programm mit gpio auf einem
esp8266 laufen lassen. Das funktionierte auf anhieb :)"** Dazu: **"Es ist bis jetzt nur der Output getestet, aber das lässt immerhin vermuten, dass der rest ähnlich gut
funktioniert."**

Stand bei der Entscheidung: nicht gebaut.

**Umgesetzt** (24.12.2026; Bedienung in [GPIO](devices/gpio.md#software-pwm), Aufbau und Tests in [GPIO_PWM](spec/GPIO_PWM.md)): `new Gpio.Pin(17).Pwm()`, `Value`
(der Typ entscheidet), `Duty`, die Frequenz von Pin, Chip und Programm, der simulierte Chip mit gerechneten Flanken; ein Thread unter Linux, FRC1 auf dem ESP8266,
ein `gptimer` auf dem ESP32; der Anteil im Devices-Panel von spark. **Auf Hardware ist davon noch nichts gelaufen**, die Teile für die ESP-Chips sind nur gegen
Header der SDKs (und Ersatz für fehlende) übersetzt. Abweichungen vom Konzept: `Hz` wird nicht mit Vorsätzen im Paket erklärt (das Paket `circuits` tut es schon,
zweimal ist E3000) - man schrieb `1000Hz`, bis die Einheiten am selben Tag nach `units.electrical` kamen; der Thread wartet mit `pselect` auf einen `eventfd` statt mit `clock_nanosleep`, damit ein neuer Wert und ein Signal ihn
wecken; auch bei Strg+C und `kill` (nicht `kill -9`) gehen die Leitungen auf 0.

### Nachtrag 22.12.2026 (spark): Ablösung des C#-spark, Restpunkte, GPIO-Simulation

**Fragen** (Stand der Liste der Gleichheit (`docs/tools/spark-parity.md`, am 27.12.2026 gelöscht, in der Historie): alle Menüs erledigt, "teilweise" nur noch Git - einzelne Zeilen
bereitstellen, die Repository-Ansicht als eigenes Fenster statt Tab - und Markdown-Canvas - eine Todo-Liste abhaken, die ein Container mit
`src=*.md` zeigt): (1) Streicht der Besitzer diese Restpunkte, oder werden sie vorher gebaut? (2) Baut er unter Windows schon mit `build.bat`
oder noch über `fire.sln`? (3) Soll das C#-spark samt `src/`, `fire.sln`, `publish.cmd` und `setup-sharp.iss` entfernt werden?

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"Die build.bat benutze ich schon länger erfolgreich. die ist soweit auf jedenfall
funktionstüchtig.

Zeilen bereitstellen brauchen wir erstmal nicht. Die Repo-Ansicht finde ich im Fenster besser, darf also auch so bleiben. Soll allerdings eine
Toolbar mit Icons bekommen statt buttons. Beschriftung kann da wo nicht eindeutig oder selten genutzt gerne vorhanden sein.
Die Todo-Liste aus md müssen wir noch bauen.
In dem Fall könnten wir auch noch 2 Bugs beheben: Wenn ich gpio code lokal laufen lassen, hol es sich über Gpio.Board.DefaultChip() den
standard-gpio. auf dem echten board funktioniert es, in der simulation nicht. Auffällig ist, dass der DefaultChip "sim" heißt, aber das gerät
in der geräteliste "gpiosim". Oder fehlt da nur ein refresh der daten in der liste? in der paketverfolgung sehe ich auch nichts.
Außerdem sind die Kästchen unterschiedlich breit. Wenn wir durch 4 oder 8 teilbare breiten nehmen, sollten sie auch skaliert stabil sein. 8px
klingt für mich eigentlich nicht schlecht. Vielleicht nehmen wir auch abwechselnd heller und dunkler grau gefärbte rechtecke, die wenn der
wert 1 ist, weinrot aufleuchten. das rot sollte sich dann auch abwechseln, damit man die bits gut unterscheiden kann

Das C#-spark können wir in dem zug dann entfernen."**

**Umgesetzt** (22.12.2026; Einzelheiten in [ROADMAP_IDE](ROADMAP_IDE.md) "Stand F5: Restpunkte des Besitzers", Bedienung in [spark.md](tools/spark.md)):
*Zeilen bereitstellen* ist in der Liste der Gleichheit (`docs/tools/spark-parity.md`, am 27.12.2026 gelöscht, in der Historie) als gestrichen vermerkt, die Repository-Ansicht bleibt ein Fenster und hat
statt der Knöpfe eine **Werkzeugleiste aus Symbolen** (Text nur bei *Fetch* - der Pfeil allein wäre mit Pull zu verwechseln - und beim selten benutzten
*Stash...*; ein Tooltip an jedem). Die **Todo-Liste aus md**: ein Klick auf ein Kästchen einer Liste, die ein Container des Canvas mit `src=*.md` zeigt, schreibt
diese Datei (nur die Marke der Zeile); ein offenes Dokument der Datei folgt, eines mit ungespeicherten Änderungen steht im Weg und die Statuszeile sagt es; der
Canvas selbst bekommt dafür keinen Rückgängig-Schritt, weil sich nur die andere Datei ändert. **GPIO in der Simulation**: die Ursache war weder der Name noch ein
fehlendes Refresh - der simulierte Chip `sim` lebt im Prozess des Programms, `gpiosim` in der Geräteliste ist der Port eines **anderen** Chips `sim` im
Treiber-Agenten von spark, und zwischen beiden gab es keine Verbindung (dazu war `DeviceHost.Trace` in der VM leer). Jetzt meldet das Programm die Pegel seines
Chips über den Geräte-Host an spark: sie stehen bei `gpio:gpiosim` in der Geräteliste (als Stellvertreter, wenn spark kein solches Gerät hat) und jede Änderung in
der Paketverfolgung; an Sprache und ABI ist nichts geändert. Die **Kästchen** sind je 8 breit, ohne Lücke, abwechselnd heller und dunkler grau und bei 1 weinrot in
zwei abwechselnden Tönen (geprüft bei 100, 125, 150, 175 und 200 %: alle gleich breit). **Offen, Frage an den Besitzer:** (a) die Namen bleiben `sim` (Chip) und
`gpiosim` (Gerät) - soll einer umbenannt werden (das änderte `Gpio.Board.DefaultChip()` bzw. die Bezeichner der Geräte)? (b) Nativ gebaute Programme haben keinen
Geräte-Host, ihr simulierter Chip wird nicht gezeigt; und die Gegenrichtung (einen Eingang aus der Geräteliste treiben) gibt es nicht - bauen? (c) Die Meldung reist
als `dev_write` mit dem reservierten Handle -2 statt über ein neues Feld von `fire_host` (keine ABI-Änderung) - so lassen oder ein eigenes Feld einführen?

**Umgesetzt (Entfernen des C#-spark, 22.12.2026):** `src/` ist ganz entfernt (`fire.Editor`, `fire.Tooling`, `fire.Project`, `fire.UI.Markup`, `fire.Git`,
`fire.Imaging`, `fire.Device.Manager`, `fire.Testing`, `fire.Benchmarks`, `forge-c`, `ember` und die drei `.props`/`.targets`), dazu `fire.sln`,
`Directory.Build.props`, `publish.cmd`, `setup-sharp.iss` und `tests/tools/merge-master.sh`. Im Repository steckt kein .NET mehr; gebaut wird mit
`build.bat` (Windows), `make` (Linux, macOS) oder `native/forge/package-dist.sh` (nur forge und die VM), der Installer ist `setup-fire.iss`
([BUILDING.md](BUILDING.md)). Keines davon benutzte etwas unter `src/`; was dort keine C#-Quelle war (die Beispielschaltungen, die Lizenz der Symbole,
*First Steps*), gibt es in `tools/spark` und `docs/tools/first-steps.md` schon. Die Prüfungen von spark sind die fire-Tests (`tools/spark/*/testing`,
`packages/*/testing`) und die Suiten `ide` und `spark` von `forge conformance`; die Prüfungen von `fire.Testing` ohne Gegenstück in fire sind nicht
nachgezogen worden (Liste im Bericht zum Entfernen - der Besitzer entscheidet). `build.bat` und `setup-fire.iss` sind hier nicht gelaufen (kein Windows),
macOS auch nicht. Stand: [ROADMAP_IDE.md](ROADMAP_IDE.md#phase-f6---ablösung-f-m6-kein-net-mehr), Phase F6.

Prüfungen von `fire.Testing` ohne Gegenstück oder mit deutlich dünnerem Gegenstück in fire (abgeglichen nach Titeln und Stichwörtern, nicht
Prüfung für Prüfung; die C#-Quellen stehen zuletzt im Commit `82101ed8` unter `src/fire.Testing`): (1) `ImageTests` (26): PNG/BMP hin und
zurück, die Pixel-Leinwand (Linie, Rahmen, Füllen, Undo, Palette, Größe); (2) `ExplorerTests` (25): Filter des Explorers, `PathTo`,
`HiddenEntries`; (3) `BackgroundCheckTests` (66): `CheckGate`, `EditLog`, `DeclarationShape`, gemerkte Ergebnisse; (4) `GitSyncTests` (76):
`DiskBaselines`, `ChangeBatcher`/`WatchFilter`, `ReloadPlanner` nach Zweigwechsel oder Pull, `TextDiff`; (5) `DebuggerTests.Plugin` (23): ein
echtes Plugin und eine statische Bibliothek debuggen; (6) `CompletionTests` (64): Sichtbarkeit und Reihenfolge der Vorschläge im Einzelnen;
(7) `StartProjectTests`: "Start aus Datei X" und die Sicherheitsregeln von Clean; (8) `BlockModelTests`/`MeshModelTests`: die einzelnen
Geometrieprüfungen; (9) `ForgeReportTests`: ein abstürzendes forge und die Eskalation beim Abbrechen. `fire.Benchmarks` maß die neun Programme
von `tests/bench` in den VM-Modi debug/release/performance mit `--check`; `tests/bench/compare/run.sh` misst nur release und nativ. Ob etwas
davon nach fire portiert wird, entscheidet der Besitzer.

### Nachtrag 23.12.2026: `List<defined int>`, der Anfangswert eines `defined`-Werts

**Frage:** Es gibt keine Schreibweise für eine Liste, deren Elemente nie `undefined` sind. **Besitzer, 23.12.2026** (wörtlich): **"Zur schreibweise der
liste: so wie List<defined int>?"** Dazu die Rückfrage: Was liefert eine generische Klasse mit `T` = `defined int`, wenn sie noch kein `T` hat (ein Feld `T v`
ohne Zuweisung, `TryReceive()` auf einem leeren Kanal)?

**Antwort des Besitzers, 23.12.2026** (wörtlich): **"Das würde man doch so initialisieren, wie jeden anderen defined wert. Also standard 0, false oder new().
Das impliziert natürlich, dass man keine defined-felder oder -properties anlegen kann, die keinen initialisierer haben, und deren Typ weder Werttyp hat, noch
standardkonstruktor bietet"**

**Frage:** `List<defined int>` mit diesen Regeln bauen, sobald der Rest der Typisierung fertig ist? Dazu als Folgerung: setzt der Konstruktor das Feld selbst,
entsteht kein Objekt vorher; eine Klasse, die sich selbst enthält (`class Node { defined Node next }`), ist ein Compilerfehler; `Box<defined N>` ist einer, wenn
`Box` ein Feld `T v` ohne Anfangswert hat und `N` keinen Konstruktor ohne Parameter; Methoden, die mit `undefined` "nichts da" melden (`TryReceive()`), dürfen
das weiter, ihr Ergebnis zählt als "kann undefined sein". **Antwort des Besitzers, 23.12.2026** (wörtlich): **"Ja, so bauen"**

**Vorschlag des Besitzers zu `TryReceive()`, 23.12.2026** (wörtlich): **"Zu der sache mit TryReceive folgender vorschlag: Man kann wiederum "undefined T"
schreiben, um explizit zu definieren, dass der typ immer undefined sein kann."** Gemessen: die Schreibweise ist frei (`undefined int x` und `undefined T Try()` sind heute
Syntaxfehler); nur `undefined lambda<int>` ist vergeben (ein Lambda ohne Rückgabewert) und bleibt es.

Stand vor dem Bau, gemessen: Zahlen, `bool`, `char`, Enums und Strings begannen schon so (`0`, `False`, `""`, erster Wert); ein `defined K k` ohne
Initialisierer war auch dann `E4000`, wenn `K` einen Konstruktor ohne Parameter hat.

**Umgesetzt** (24.12.2026, [DEFINED_TYPE_ARGUMENTS](spec/DEFINED_TYPE_ARGUMENTS.md); SPEC 5.8, 8.5, 8.10b; Feature-Stufe 10): `defined` in jedem Typargument, VM
und nativ, auch in `is of`, `copy!`, JSON und über die Grenzen von Modulen; `new K()` als Anfangswert von Feldern, Auto-Properties, statischen Feldern und
eines `T v`; `undefined T`. Dabei festgelegt, was die Regeln oben offenließen: `undefined T` heißen `Receive`/`TryReceive` der Kanäle, `Dictionary.Get(key)`,
`Handler.Live`, `Data`: `FirstOrDefault()`, `QueryOne<T>`, `Find<T>`; aus gewöhnlichen Werten gefundene Typargumente sind ohne `defined`; `T[]` bleibt ein
gewöhnliches Array, `List<defined int[]>` ist ein Compilerfehler, ein Lambda-Typ kennt kein `defined`; eine lokale Variable `defined Dog d` braucht weiter ihren
Wert (die Regel des Besitzers spricht von Feldern und Properties); eine Methode, deren Ergebnis `undefined` sein kann, ersetzt keine, deren Ergebnis es nie
ist (`TC041`). Die Warnungen `TC022` im Repository: vorher 133; keine davon kam aus dem Element einer Liste, sie gingen durch `defined` an Konstanten
und Feldern weg (vor allem `regex` und spark) - nachher 40.

### Nachtrag 23.12.2026 (spark 4): Rest der Typisierung, acht Fragen zu Sprache und spark, Tabs beim Schließen

**Fragen**, mit Empfehlung: (1) `Sum()` und `Average()` von linq nur für Zahlen (`["a", "b"].Sum()` gibt heute `"0ab"`)? Empfehlung: ja, beim
Umbau von linq. (2) `Data.Group.Key` typisieren (`Group<K, T>`, heute `any`)? Empfehlung: ja. (3) `undefined lambda<int> f = (int x) => { return x }`
ist ein Fehler, `(int x) => x` erlaubt? Empfehlung: so lassen. (4) Der simulierte GPIO-Chip heißt `sim`, das Gerät in der Liste `gpiosim`?
Empfehlung: beide `sim`. (5) Simuliertes GPIO nativ gebauter Programme in spark zeigen und Eingänge aus spark setzen? Empfehlung: beides bauen, aber
später. (6) "Durchsuchen"-Knopf beim Speicherort in "Neues Projekt"? Empfehlung: einbauen. (7) Abhaken einer Aufgabe im Canvas rückgängig machen?
Empfehlung: ergänzen. (8) Eine Projektdatei über "Datei öffnen" im Vollmodus: heute als Text? Empfehlung: nachfragen, ob das Projekt geöffnet werden soll.
Dazu der Rest der Typisierung: die Breite in Arrays als Typargument (`List<int[8][]>` gilt zur Laufzeit als `List<int[]>`), die Einheit in Arrays
von Arrays (`float:m m[][]`), die Erweiterungen für Interfaces; unveränderliche Typen als eigenes Thema.

**Antwort des Besitzers, 23.12.2026** (wörtlich): **"Dann lass uns den Rest der Typisierung einreihen. Unveränderliche Typen bleiben vorerst offen.
Ja, mache es bitte genau wie empfohlen. Halte Punkt 5 als offen fest. Zu spark habe ich noch etwas: Wenn ein Projekt oder eine Solution geschlossen
wird, sollten sich auch alle Dokument-Tabs, die dazu gehören, schließen."**

Stand bei der Entscheidung: nicht gebaut. Eingereiht: der Rest der Typisierung, (1), (2), (4), (6), (7), (8) und die Tabs. (3) bleibt wie es ist. **Offen, für später:** (5)
und unveränderliche Typen.

**Zu (4), Besitzer, 23.12.2026** (wörtlich): **"Gespeicherte Einstellungen mit dem alten Namen "gpiosim" müssen nicht übernommen werden."**

**Umgesetzt** (23.12.2026: (4), (6), (7), (8) und die Tabs; Bedienung in [spark.md](tools/spark.md)): **Tabs:** mit einer Solution oder einem Projekt
schließen alle Dokumente, deren Datei in ihrem Ordner, im Ordner eines ihrer Projekte oder in dessen Dateiliste liegt (jede Gruppe, auch angepinnte; dazu die
Änderungsansichten, die Ausgabe von Generatoren und die Dateibetrachter solcher Dateien). Beim Öffnen einer anderen Solution bleibt offen, was auch zu ihr gehört; *Remove from
Solution* schließt die Dokumente des Projekts, außer ein anderes Projekt der Solution verweist darauf. Bei verschachtelten Projekten zählt der innerste
Ordner. Nach ungespeicherten Änderungen wird zuerst gefragt; *Abbrechen* bricht das Ganze ab, bevor etwas geschlossen ist. Die Liste der offenen
Dokumente wird vorher gespeichert und kommt beim nächsten Öffnen wieder - auch wenn die Solution im kleinen Modus verlassen wurde (dort ging sie bisher
verloren). *Remove Folder from Solution* und der Wechsel zwischen kleinem und Vollmodus schließen nichts. **(4):** Das Gerät heißt `gpio:sim`, ohne Alias und
ohne Übernahme: ein gespeichertes `gpio:gpiosim` ist ein Gerät, das es nicht mehr gibt. Der bloße Name `sim` ist in
`DeviceManager.Get` mehrdeutig, sobald ein Programm auch die Treiber für I2C oder SPI hat (`i2c:sim`, `spi:sim`): dann `gpio:sim` schreiben. **(6):** *Durchsuchen...* neben
dem Speicherort; der gewählte Ordner ist der, in dem der neue entsteht, der Name folgt weiter. **(7):** Rückgängig und Wiederholen im Canvas ändern in der anderen Datei nur
die Zeile der Aufgabe, auch wenn sie verschoben ist; ist sie nicht mehr so, wie der Canvas sie hinterlassen hat, geschieht nichts, und die Statuszeile sagt es. Hat ein offenes Dokument
der Datei ungespeicherte Änderungen, geschieht wie beim Abhaken selbst auch nichts, der Schritt bleibt aber für später. **(8):** *Datei öffnen* fragt im Vollmodus bei `.fireproj` und
`.firesln`: Projekt öffnen, als Text öffnen, Abbrechen. Der kleine Modus und der Explorer sind unverändert.

**Umgesetzt** (23.12.2026: der Rest der Typisierung): **Breite und Einheit in Arrays als Typargument:** `List<int[8][]>` ist zur Laufzeit kein
`List<int[]>` mehr, `List<float:m[]>` kein `List<float[]>` und kein `List<float:s[]>` - bei `is of`, Cast, Parameter und als Überladung; dabei behoben: ein
`List<int[8][]>` nahm bis dahin kein `int[8] a[]` an, ein Feld `T a[]` eines `Box<int[8]>` auch nicht, und `new T[n]` machte dort ein `int[]`. Der Typprüfer
vergleicht die Breite dort jetzt auch. **Einheit in Arrays von Arrays:** `float:m a[][]` neben `float:s a[][]` sind Überladungen; geprüft wurde die Einheit
schon vorher. `E4000` bleibt für die Breite einer einzelnen Zahl (`int n` neben `int[8] n`). Funktionsstufe 9 (`TypeArgArrays`).

**Umgesetzt** (23.12.2026): **Bedingungen, die noch fehlten:** `ref T x`, `T v[]` und ein Array durch `any` mit geschriebenem Typargument
(`f.Total<float>(["Ann"])`) werden zur Laufzeit geprüft. Ein `any[]`, `List<any>` oder `Dictionary<..., any>` an einen Parameter, dessen `T` eine Bedingung
hat, verlangt wie ein `any` den Cast (`TC002`); im Repository betraf das keine Stelle.

**Umgesetzt** (23.12.2026: Interfaces erweiterbar, Entscheidung vom 22.12.2026; SPEC 5.5.2): `class extends IFoo<T>` gibt jeder Klasse, die das Interface
implementiert, die Methoden des Blocks, dazu Werten vom Typ des Interfaces, bei `IEnumerable<T>` und `IReadOnlyList<T>` auch Arrays und Strings. Eine
Methode der Klasse selbst geht vor. linq hat statt der zwei Weiterleitungen für `List<T>` und `T[]` nur noch einen Block `class extends IEnumerable<T>`;
damit haben auch Dictionary, HashSet, Strings und eigene Klassen `Where`, `Select` und die übrigen. Dabei behoben: eine linq-Abfrage über Elemente, die erst beim
Durchlaufen entstehen (die Paare eines Dictionary), griff auf zerstörte Objekte zu; statisch gelinkte Programme mit einer Erweiterung einer Klasse aus einer
Library ließen sich nicht binden, wenn die Klasse ein privates `ToString` hat; `Scene.Raycast` von scene3d.physics las ein Feld, das es nicht gibt (`o.h`
statt `o.H`) - gefunden, weil Methoden von `class extends` jetzt geprüft werden.

**Umgesetzt** (23.12.2026: (1), SPEC 5.5.1): `Sum()` und `Average()` ohne Lambda haben die Bedingung `where T is of int, is of float, is of word` (jede Breite
und Einheit): `["a", "b"].Sum()` ist ein Fehler (`E4013`). Eine Methode mit Bedingung an einer `List<any>`, einem `Query<any>` oder einem `any[]` verlangt den
Cast wie ein `any` als Argument (`TC002`); ein `Query<any>` (auch von `SelectField`) wirft dort zur Laufzeit, `Sum(x => x!float)` geht. `word` ist als
Typargument jetzt zur Laufzeit bekannt (`List<word>` galt als `List<any>`). **Offen:** ein Literal mit zwei Einheiten (`[1m, 50cm]`), siehe die Frage dazu.

**Umgesetzt** (23.12.2026: (2)): `GroupBy` gibt `Data.Grouping<K, T>`, die Gruppen sind `Data.Group<K, T>` mit `K Key`; `K` kommt aus dem Lambda. Im Repository
betraf es eine Stelle (ein Test). Dafür sind abgeleitete Typargumente zur Laufzeit jetzt auch bei Enums und Klassen mit eigenen Typargumenten bekannt.

**Frage** (23.12.2026): Was ist ein Literal ohne Ziel mit zwei Einheiten einer Dimension, `[1m, 50cm]`? Heute behält jedes Element seine Einheit, und
`[1m, 50cm].Sum()` wirft. Die Einheit des ersten Elements geht für `float` ohne Verlust (`float:m a[] = [1m, 50cm]` gibt `1m 0.5m`), für `int` nicht:
`int:m a[] = [1m, 50cm]` gibt heute ohne Warnung `1m 0m`. Möglich: (a) so lassen; (b) die feinste Einheit der Elemente (`100cm 50cm`, wie
`Math.Sum([1m, 50cm])` = `150cm`); (c) die Einheit des ersten Elements, bei ganzen Zahlen, die nicht aufgehen, als `float`.
Empfehlung: (b), und eine Warnung, wo ein ganzzahliges Ziel mit Einheit einen Wert verliert (`int:m a[] = [1m, 50cm]`).

**Antwort des Besitzers, 24.12.2026** (wörtlich): **"Beides so umsetzen"**

**Umgesetzt** (24.12.2026): ein Literal ohne Ziel mit eigener Einheit steht in der feinsten Einheit seiner Elemente, auch geschachtelt und als `float`
([DEFINED_LITERALS](spec/DEFINED_LITERALS.md#8-the-unit-of-a-literal) Abschnitt 8); eine Konstante, die darin nicht in einen `int` passt, ist `TC001`. `TC007` meldet
jetzt auch die Elemente eines Literals (`int:m a[] = [1m, 50cm]`), und nicht mehr eine Konstante, die aufgeht (`int:m x = 200cm`). Verschiedene
Dimensionen, eine Zahl ohne Einheit oder eine erst zur Laufzeit bekannte Einheit im Literal: jedes Element behält seine Einheit, wie bisher. Im
Repository warnt keine Stelle.

**Rest der Typisierung** (24.12.2026): `new List<int:m>([1m, 50cm])` meldet `TC007` wie das Array. `.Select((int x) => x!int[16])` gibt ein `Query<int[16]>`
(vorher `Query<int>`: `List<int> l = ….ToList()` ist dort jetzt `TC001`). Abgeleitete Typargumente sind zur Laufzeit auch bei Arrays und Lambda-Typen bekannt.
`names.Head` und `text.Half` sind Methodenreferenzen (SPEC 4.2.2). **Offen:** eine Überschreibung mit anderem Rückgabetyp (`string F()` über `int F()`) wird nicht
gemeldet, ebenso wenig eine eigene Methode, die eine Erweiterungsmethode des Interfaces mit anderem Rückgabetyp ersetzt; nur ein verlorenes `defined` ist
`TC041`. Bei der Implementierung eines Interfaces ist der falsche Rückgabetyp `TC041`.

**Frage:** Soll eine Überschreibung mit unpassendem Rückgabetyp ein Fehler werden, nach derselben Regel wie beim Interface, auch bei einer eigenen Methode, die
eine Erweiterungsmethode ersetzt? Empfehlung: ja; der Versuch traf keine Stelle im Repository. **Antwort des Besitzers, 24.12.2026** (wörtlich):
**"Als Fehler melden"**

Stand bei der Entscheidung: nicht gebaut.

**Umgesetzt** (24.12.2026): beides ist `TC041`, auch im laxen Modus, nach der Regel der Interface-Methode: derselbe Typ, eine abgeleitete Klasse, ein `int` für
`float`, alles für `undefined` und `any`. Bei generischen Basen gilt der eingesetzte Typ (`string F()` über `T F()` von `Box<int>`). Eine Überschreibung ohne
geschriebenen Typ gibt `any` und wird nicht verglichen (`TC005` warnt). Überschriebene Properties folgen der bestehenden Regel der Interface-Properties
(`E4066`: gleicher Werttyp und gleiche Einheit, eine abgeleitete Klasse nur bei `get`), gemeldet als `TC041`. Im Repository trifft es nur den Testfall
`native/5694` (`string Head()` über `T Head()` der Erweiterung), der jetzt `int` gibt.

**Gefunden** (24.12.2026): die Prüfung verglich das Ergebnis wie eine Zuweisung. Damit ging `int F()` oder `bool F()` für `string F()` durch (eine Deklaration
`string` nimmt den Text des Werts, D14), ebenso `char` für `int` und `List<string>` für `List<int>` - der Wert kam aber unverändert an, und `i.F().Length`
warf. Das galt bei Interfaces schon länger. **Besitzer, 24.12.2026** (wörtlich): **"Wie bitte, was?? Wir haben doch explizit definiert, dass das nicht
akzeptiert, sondern abgewiesen wird."** **Umgesetzt** (24.12.2026): das alles ist `TC041`, bei Interfaces, Überschreibungen und ersetzten
Erweiterungsmethoden (`types/3288`).

**Frage des Besitzers, 24.12.2026** (wörtlich): **"Gibt es sonst noch lücken, wo inkompatible typen zugewiesen werden können?"** Geprüft: 28 Typen
gegeneinander an 33 Stellen (Variable, Feld, Property, Parameter, Ergebnis, Element, Interface, Überschreibung, Lambda, Methodenreferenz, ...).
**Gefunden und geschlossen** (24.12.2026), alles schon vorher entschiedene Regeln:
(1) Parameter einer Implementierung: Typargumente, Lambda-Signaturen, Array-Elemente (`any[]` für `int[]`) und der Typ eines `ref`-Parameters wurden nicht
verglichen (`TC041`, `types/3289`; `types/2891` hielt `any[]` für `int[]` noch für richtig, zur Laufzeit warf es).
(2) Properties eines Interfaces: das `T` von `IBox<int>`, Lambda-Signaturen, `byte[]`/`int[]` und Typargumente über ein weiteres Interface wurden nicht verglichen
(`TC041`, `types/3290`); bei `in T` war der Setter genau verkehrt herum (`E4066`, `types/3140`, `types/3291`).
(3) Aufruf eines Lambda-Werts: die Argumente wurden nicht geprüft, erst die Laufzeit warf (`TC002`/`TC037`, `types/3292`, `types/3294`).
(4) Methodenreferenz: `int` als `word` und umgekehrt ging durch (`TC038`, `types/3293`).
**Besitzer, 24.12.2026** (wörtlich): **"Zu der word-lücke: "word lambda g = T.B mit int B() ergibt 70000": Löse das bitte so, dass die Zuweisung schon zur
Compilezeit einen Fehler wirft"** - so umgesetzt, an jeder Stelle, an die die Referenz geht (Variable, Property, Argument, Ergebnis, Element).

**Frage:** ein `int` für `float` war nach SPEC 8.5 erlaubt, der Wert bleibt aber ein `int`: `m.Half() / 2` gibt bei 5 `2`. Möglich: (a) auch abweisen, wie bei
Properties; (b) erlauben und umwandeln. Empfehlung: (a).

**Antwort des Besitzers, 24.12.2026** (wörtlich): **"int abweisen"**

Stand: **Umgesetzt** (24.12.2026): `int F()` für `float F()` ist `TC041`, bei Interfaces, Überschreibungen und ersetzten Erweiterungsmethoden (`types/3288`). In einer
Methode mit Ergebnis `float` wandelt `return 5` weiterhin um.

**Nachfragen:** (1) Abhaken und Rückgängig einer Aufgabe, deren Datei offen ist und ungespeicherte Änderungen hat: spark verlangt erst das Speichern -
stattdessen die Zeile im offenen Dokument ändern? (2) Angeheftete Tabs schließen mit ihrer Solution und kommen angeheftet zurück - so richtig?

**Antwort des Besitzers, 23.12.2026** (wörtlich): **"Zu frage 1: Wird der haken dann direkt in der datei gespeichert? Dann können wir das verhalten
gerne vorerst so lassen. 2: Ja genau so. Beim schließen des projekts sollten wir dann einen sammeldialog für alle ungespeicherten änderungen anzeigen."**

Stand: (1) bleibt vorerst: der Haken wird sofort in die Datei geschrieben (`Workbench.WriteFileFor`). (2) bleibt. **Umgesetzt** (23.12.2026): ein Dialog für alle
Dokumente mit ungespeicherten Änderungen, die zusammen schließen (`UnsavedDialog`, `Workbench.AskToClose`), mit einem Häkchen je Dokument: Speichern sichert die
angehakten, Nicht speichern keins, Abbrechen schließt nichts. Bei einem einzigen Dokument bleibt die bisherige Frage; beim Beenden von spark gilt dasselbe für
alle offenen Dokumente. Test: `CloseProjectTests.OneDialogForAll`.

### Nachtrag 23.12.2026: Bedingungen von Typparametern (`where`), die offenen Punkte

**Fragen** (Vorschlag `docs/spec/CONSTRAINTS.md`), mit Empfehlung: (1) Deklarierte Typen prüfen (`Kennel<string> k`)? Empfehlung: ja, als Fehler.
(2) Arrays und Strings bei `where T is of IEnumerable` überall annehmen, und dort wie sonst `generic IEnumerable` verlangen? Empfehlung: beides.
(3) `where` auf das `T` der Klasse in einer Methode einer gewöhnlichen generischen Klasse? Empfehlung: erlauben. (4) Erfüllt `int` die Bedingung
`is of float`? Empfehlung: nein, wie bisher. (5) Prüfung zur Laufzeit bei `any`? Empfehlung: den Elementtyp des Arrays prüfen, den Rest weglassen.

**Antwort des Besitzers, 23.12.2026** (wörtlich): **"1: Ja natürlich. Das sollte als fehler gemeldet werden. 2: ich würde dort wie empfohlen
"generic IEnumerable" als vergleichstyp einführen 3: Das wäre gut, geht ja gut mit 2 zusammen. 4: Das sollte auf jeden Fall so bleiben 5: Was ist
mit "den Rest weglassen" gemeint?"**

**Nachfrage zu (5), Besitzer, 23.12.2026** (wörtlich): **"Warte mal.. hatten wir nicht definiert, dass any gecastet werden muss?"**

**Frage:** Soll `any` bei Methoden mit `where` einen Cast verlangen und die Laufzeit den Rest vollständig prüfen? (Gemessen: `M.G(a)` mit `any a`
und `G<T>(T x) where T is of Animal` meldet nichts, auch strikt nicht; ein `int`-Parameter meldet `TC002`.)

**Antwort des Besitzers, 23.12.2026** (wörtlich): **"Cast verlangen"**

Stand: (1) bis (3) und (5) nicht gebaut, eingereiht; (4) bleibt. Zu (5): ein `any` an einen Parameter, dessen `T` eine Bedingung hat, ist lax eine
Warnung, strikt ein Fehler (`M.G(a!Animal)`); was der Compiler nicht beweisen konnte (lax, Aufruf auf einem `any` wie `f.Total()`), prüft die Laufzeit
beim Aufruf, für jede Form der Bedingung. Methodenaufrufe auf `any` bleiben ohne Cast erlaubt.

**Umgesetzt** (23.12.2026, SPEC 5.8 und 5.5.1): (1) deklarierte Typen prüft `E4013` überall, wo ein Typ mit Typargumenten steht (`types/3248`).
(2) `is of generic IEnumerable` und `is of generic IReadOnlyList` nehmen auch Arrays, Puffer und Strings; ohne `generic` ist es `TC045` (`native/5688`,
`types/3249`). (3) `where` auf das `T` der Klasse in Methoden gewöhnlicher generischer Klassen und von `class extends List<T>` (`native/5689`,
`types/3250`). (4) unverändert. (5) `any` an einen Parameter mit Bedingung verlangt den Cast (`TC002`, `types/3251`, `3252`; im Repository war nichts
anzupassen); die Laufzeit prüft beim Aufruf jede Form der Bedingung (`native/5690`, neuer Befehl `CheckWhere`, Feature-Stufe 8). Gemessen je bewiesenem
Aufruf in einer engen Schleife: nativ etwa 1 ns, in der VM etwa 5 bis 20 ns. Dazu gefunden: die VM las die Typargumente eines Aufrufs über das Ende der
Liste hinaus, wenn das letzte nicht bekannt war (Absturz, `native/5687`), oder wenn ein Aufruf über `any` weniger nennt, als die Methode hat
(`native/5691`, auch nativ); ein Index hinter dem Ende gilt jetzt als "nicht bekannt". Was klein übrig bleibt: [CONSTRAINTS](spec/CONSTRAINTS.md).

### Nachtrag 23.12.2026: Elemente von Listen, Prüfung auf `undefined`, `Sum()`

**Fragen** (aus der Umsetzung der Array-Elemente und der Breite von Typargumenten), mit Empfehlung: (1) `defined int d = list[0]`, `dict["a"]` und
`foreach` über eine Liste bleiben still, werfen bei `undefined` aber genauso: wie bei Arrays melden (346 weitere Warnungen im Repository)?
Empfehlung: ja. (2) `if (n != undefined) { defined int d = n }` meldet trotz der Prüfung `TC022`: die Prüfung bei lokalen Variablen anerkennen?
Empfehlung: ja. (3) `Sum()` auf `byte[]`, `int[8]`, `int[16]` wirft, wenn die Summe nicht in die Breite passt (`[200, 100]` als `byte[]`): in
`int` rechnen? Empfehlung: ja. (4) `Sum()` auf Zahlen mit Einheit wirft: soll die Summe von Metern Meter ergeben? Empfehlung: ja.

**Antwort des Besitzers, 23.12.2026** (wörtlich): **"Setze die 4 Punkte bitte um. Vielleicht ist es besser, wenn wir zahlenliterale nur nach int
oder float auflösen."**

Stand bei der Antwort: (1) bis (4) nicht gebaut, eingereiht nach den Constraints. Zu den Zahlenliteralen gemessen: ohne Ziel ist ein Literal schon heute immer
`int` oder `float` (`var a = [200, 100]` ist ein `int[]`, `Sum()` gibt 300). Zu `byte` wird es nur, wo das Ziel es sagt (`byte b[] = [200, 100]`,
ein `byte`-Parameter).

**Umgesetzt** (23.12.2026):
*(1) Elemente von Listen und Dictionaries* (SPEC 8.10b): `list[i]`, `dict["a"]`, `KeyValuePair.Value` und die Variable eines `foreach` über `List`,
`IReadOnlyList`, `Dictionary` und Ableitungen können `undefined` sein; wo ein definierter Wert verlangt ist, meldet das `TC022`. Ein eigener
`operator[]` ohne `defined` im Ergebnis zählt wie ein Methodenergebnis. Die 346 Stellen im Repository sind umgestellt (`?? 0`, `continue` bei
`undefined`, `trust` nur in `packages/ui.code`). Noch still: `foreach` über eine `Query` oder ein `IEnumerable`. Fall `types/3245`.
*(2) Prüfung auf `undefined`*: `if (n != undefined)`, `if (n == undefined) return` und die Bedingung einer Schleife machen eine lokale
Variable oder einen Parameter bis zur nächsten Zuweisung definiert (nicht, wenn ein Lambda oder `ref` sie ändern kann). Fälle `types/3243`, `3244`.
*(3) `Sum()`* von `byte`, `int[8]`, `int[16]` - Arrays, Puffer, Listen, Abfragen, auch `Sum(fn)` - rechnet in `int` und gibt ein `int`; `int[32]`
ebenso, wo `int` 64 Bit hat. `int[64]` bleibt `int[64]`; `float[32]` rechnet in `float` und rundet das Ergebnis einmal auf `float[32]`. Fall
`native/5685`.
*(4) `Sum()` und `Average()` mit Einheit*: `[1m, 2m].Sum()` ist `3m`, `Average()` `1.5m`, auch für die Typprüfung. Die Summe einer leeren Folge ist
0 in der Einheit des Typs, wo er bekannt ist; `Average()` einer leeren Folge wirft weiter `LinqEmptyException`. Ein Literal mit zwei Einheiten
(`[1m, 50cm]`) hat weiter den Elementtyp `int` ohne Einheit, und jede Methode von linq lehnt es ab: das Array deklarieren
(`int a[] : m = [1m, 50cm]`). Fall `native/5686`, statische Typen `types/3246`. Details: [ARRAY_EXTENSIONS](spec/ARRAY_EXTENSIONS.md) 6.
*Zahlenliterale:* bleiben ohne Ziel `int` oder `float`. Eine Stelle wich ab und ist behoben: `var i = [1]` wählte neben `F(int v[])` die schmalere
Überladung `F(int[8] v[])` (ebenso `float[32]` neben `float`), wenn sie zuerst stand, und warf dann. Fall `types/3247`.

### Nachtrag 23.12.2026 (spark 3): Explorer-Knöpfe, doppelte Fehler

**Fragen:** (1) Die Fehlerliste (und `get_diagnostics` über MCP) zeigt denselben Fehler zweimal, wenn `forge serve` und ein Build ihn beide
melden (einmal mit vollem, einmal mit relativem Pfad): zusammenfassen? (2) `docs/tools/spark.md` nannte Explorer-Knöpfe, die es in der
Fire-Fassung nicht gibt (Collapse All, Expand All, Track Active Document als Schalter, Properties, das Überlaufmenü "…" in einem schmalen
Panel): bauen?

**Antwort des Besitzers, 23.12.2026** (wörtlich): **"Bau die Knöpfe gerne ein. Doppelte Fehler fasse auch gerne zusammen."**

**Umgesetzt** (23.12.2026; Bedienung in [spark.md](tools/spark.md), "The tool bar of the solution explorer" und "Error List"):
*Explorer-Knöpfe:* Die Leiste des Solution Explorers ist jetzt ein ToolStrip (im Code gebaut, `Explorer.MakeTools` - das Markup erlaubt einen
ToolStrip nur im DockManager). Zu den sieben bisherigen Knöpfen kommen **Collapse All**, **Expand All** (wie im C#-spark: die Projektmappe bleibt
offen, ein einzelnes Projekt ohne Mappe auch; die Auswahl wandert zur noch sichtbaren Zeile), **Track Active Document** als Schalter (Einstellung
`explorerTrackActive`, wie *Show All Files* gemerkt; *Sync with Active Document* bleibt) und **Properties** (Projekt, Ordner, Verweise: der
Eigenschaften-Dialog des Projekts; Mappe: was *Properties* im Menü der Mappe öffnet; Datei oder nichts: das Properties-Panel nach vorn) - mit vier
neuen Symbolen in `spark-icons.ttf`. Das **Überlaufmenü** ist das des ToolStrips (der kleine Pfeil am Ende statt "…"): es gab es schon, es ging
aber bei keiner Leiste auf - `RowWidth` der Einträge war privat, das Menü fragt jeden Eintrag danach, der Fehler kam aus `Root.Update`. Behoben in
`packages/ui.docking` mit Pakettest (`OverflowMenuTests`). Bei der ersten Panelbreite (240) passen die sieben alten Knöpfe, die vier neuen stehen
im Menü, bis das Panel breiter gezogen wird. **New Folder auf der Mappe oder einem Mappenordner** legt einen Mappenordner an (auf der Platte und
in `folders` der `.firesln`); Mappenordner sind Zeilen vor den Projekten, ein Projekt liegt in der Zeile des Ordners über seinem eigenen (auch
ohne Eintrag in `folders`, wie im C#-spark); ihr Menü: Add, Add folder, Open Folder, Remove Folder from Solution. Abweichungen vom C#-spark:
die Reihenfolge der Knöpfe (die alten zuerst), *New Project* auf einem Mappenordner schlägt den Ordner nicht als Ort vor, und *Properties* der
Mappe ist der Dialog des Startprojekts (so macht es das Menü der Mappe in der Fire-Fassung). Logik in `spark.services` (`SolutionFolders`,
`ExplorerTree.StaysOpen`/`SelectedAfterCollapse`), Tests `ExplorerTreeTests`, `ExplorerToolbarTests` (Bilder `explorer-toolbar-wide.png`,
`explorer-toolbar-narrow.png`).
*Doppelte Fehler:* Die Fehlerliste und `get_diagnostics` zeigen einen Fund einmal (`Spark.Services.DiagnosticMerge`): gleiche Datei (ein
relativer Pfad ist die Datei eines vollen Pfads, der mit ihm endet), Zeile, Code und Meldung, gleiche Spalte, wo beide eine haben (0 passt auf
jede). Gezeigt wird der reichere Eintrag (Spalte und voller Pfad). Die Quellen behalten ihre Einträge - meldet die Analyse des Editors den Fund
nicht mehr, bleibt die Zeile des letzten Builds bis zum nächsten Build, wie bisher. `McpTests.EndToEnd` prüft wieder streng: der Fund steht in
der ersten Zeile und genau einmal; die wörtliche alte Erwartung (`Error E3000 main.fire:` als erste Zeile) gilt nicht mehr immer, weil der
zusammengefasste Eintrag den vollen Pfad trägt, sobald `forge serve` ihn gemeldet hat. Tests: `DiagnosticMergeTests`, `F1Tests.OneRowPerFinding`.

**Nachfrage:** Bei der Standardbreite liegen die vier neuen Knöpfe im Überlaufmenü: nach vorn holen?

**Antwort des Besitzers, 23.12.2026** (wörtlich): **"Neue Knöpfe nach vorn"**

**Umgesetzt** (23.12.2026): Reihenfolge jetzt New file, New folder, Collapse All, Expand All, Track Active Document, Properties, Show All Files;
dahinter (bei Standardbreite im Überlaufmenü) Read the solution again, Sync with Active Document, Rename, Delete.

### Nachtrag 22.12.2026 (7): Reste nach dem Aufräumen, Symbole für Farbe und Füllung

**Fragen** (aus dem Aufräumen nach dem C#-Ausbau): (1) Rund 750 Kommentare in 270 Dateien nennen noch ihre C#-Herkunft ("port of
src/fire.Compiler/Parser.cs"): umformulieren? (2) Die großen Entwurfsdokumente (`FORGE_C.md`, `NATIVE_BACKEND.md`, `STACKTRACE.md`, `VM_C.md`)
haben nur einen Statusvermerk: ganz umschreiben? (3) forge schreibt "Generated by fire.Native" / "Generated by fire.Compiler" in generierte
Dateien und erkennt seine eigenen alten Dateien an diesem Text (`native/forge/build/builder.c`, `tests/linkage/esp8266-project/old-*`):
umbenennen geht nur, wenn beide Texte erkannt werden.

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"Der Statusvermerk reicht vorerst, die Kommentare können später umformuliert werden. 3 sollten
wir vielleicht noch ändern. Halte die Punkte einfach fest. Angehen können wir sie später.
Zu den neuen spark-wünschen noch etwas: Es wäre schön wenn farbe und füllung als farbiges icon daherkämen (zb farbige rechteck-outline und
farbig gefülltes rechteck)"**

Stand: (1) bis (3) festgehalten, nicht gebaut, für später. Die Symbole für Farbe und Füllung: gebaut, siehe Nachtrag (spark 2).

### Nachtrag 22.12.2026 (spark 2): schmaler Modus, Neues Projekt, Einstellungen

**Antwort des Besitzers, 22.12.2026** (wörtlich, ohne vorherige Frage): **"Ich habe noch dinge zu spark, die ich gerne einschieben würde:

Im schmalen Modus:
- Öffnen soll auch solutions und projekte erkennen. ich weiß nicht, ob das aktuell der fall ist.
- Neu soll ein Submenü werden, das alle relevanten Items inkl. Projekt/Solution enthält.
- Hilfe wird als Submenü zum Menü hinzugefügt
- Markdown-Editor:
  - Doch wieder eine Toolbar im Editor, mit den Editing Tools. Auch Füllung und co. Nur die Ansicht (Text & Vorschau und co) ist oben in der
    Titelleiste. Außerdem bleiben die Werkzeuge oben. Diese allerdings rechts als Symbole, wo aktuell die Toolbar mit den Formatierungsoptionen
    sitzt.

Allgemein:
- Neues Projekt verbessern: Das Design allgemein ist nicht gut. Eine kleine Beschreibung zu den Elementen wäre schön (Also praktisch jedes
  Element 2-Zeilig: Titel & Beschreibung).
- Neues Projekt/Solution soll standardmäßig in $home$\spark\$SolutionName$ gehen. Untergeordnete Projekte dann jeweils in Unterordnern. So
  lange der User den Pfad nicht anfasst, soll der Solutionpfad automatisch angepasst werden.
- Kannst du für die Bereichswahl in den Einstellungen zwei verschachtelte ItemsViews nehmen? Sodass wir fixe Überschriften mit den
  Übergeordneten Kategorien haben, und darunter wählbar und leicht abgesetzt die Bereiche. Wenn du eine bessere Idee hast, natürlich gerne so.
  Es geht nur drum, dass du meinen gedanken vom design her verstehst"**

**Umgesetzt (22.12.2026):** Menü des schmalen Modus: *Neu* und *Hilfe* sind Untermenüs; *Öffnen* erkennt `.firesln`/`.fireproj` (vorher: als
Text geöffnet, Modus blieb schmal). Markdown-Editor schmal: Ansicht in der Pille, Canvas-Werkzeuge rechts als Symbole, Bearbeitungswerkzeuge
samt Farbe/Füllung/Löschen in einer Leiste im Editor (`spark.api` 1.12: `ToolItem.Place`, `ChoiceIcons`, `IconOnly`); Farbe = Rechteck-Umriss,
Füllung = gefülltes Rechteck, jeweils in der gewählten Farbe (Nachtrag (7)). Neues Projekt: zweizeilige Zeilen, Speicherort
`<home>/spark/<Name>` folgt dem Namen bis zur eigenen Eingabe, Projekte in Unterordnern, *Zur Solution hinzufügen* bei offener Solution.
Einstellungen: feste Kategorie-Überschriften, darunter eingerückt die Bereiche; *Allgemein* geteilt in *Allgemein*, *Editor*, *Boards*. Tests
`SmallMenuTests` (3), `DialogDesignTests` (3). Einzelheiten in [ROADMAP_IDE](ROADMAP_IDE.md), "Stand F5: schmaler Modus, Neues Projekt,
Einstellungen". Nicht geprüft: Windows, macOS. Offen (Lesart von "Werkzeuge", Aufteilung von *Allgemein*, kein Durchsuchen-Knopf): siehe dort.

### Nachtrag 22.12.2026 (6): offene Fragen (Konstruktoren, linq, Warnungen, Aufräumen)

**Fragen:** (1) Überladungen: ein Lambda über `any` wirft und verlangt einen Cast; Konstruktoren, die sich nur in der Lambda-Signatur
unterscheiden, bleiben ein Fehler; `generic X` rangiert direkt hinter dem exakten Typ. (2) Welche der offenen Ausnahmeregeln
(`docs/spec/TYPE_RELATION_EXCEPTIONS.md`) strenger werden. (3) linq: eine Variable vom Typ `IOrderedEnumerable<T>` erreicht nur `ThenBy` und
`foreach`. (4) Warnungen aus generierten Markup-Skripten zeigt nur der Build: im Editor zeigen oder aus dem Build nehmen? (5) Nach dem
C#-Ausbau: `images/old-icons/`, den dotnet-Rückfall in ember und den Hinweis in `cvm.c` entfernen? Dokumente umschreiben? Ersatz für
`fire.Benchmarks`? Dazu der Merkposten tcc.

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"Zu den Fragen:

* Überladungen: Die Sache mit den Konstruktoren müssten wir noch angehen, wenn es noch nicht geht. Die soll man mit verschiedenen Lambdas
überladen können. Der Rest passt.
* Ich hatte mir die Regeln angeschaut. Das meiste ist so in ordnung.
* IOrderedEnumerable sollte eigentlich auch IEnumerable implementieren. können wir schon interfaces von interfaces und mehrere abstammungen?
* Das sollte erstmal im Build reichen. Halte das vielleicht irgendwo fest.
* old-icons sollen bleiben. der rest kann weg. Die Dokumente müssen wir entsprechend umschreiben. benchmarks müssten unter /tools/bench
existieren

Zu den älteren posten:

* tcc musste nur noch getestet werden, oder?"**

Stand und gemessen dazu: `interface IOrderedEnumerable<out T> : IEnumerable<T>` gibt es schon; Interfaces von Interfaces und mehrere
Abstammungen (`interface IC : IA, IB`, `class Y : Base, IA, IB`) gehen. Die Lücke liegt woanders: an einer Variablen vom Typ `IEnumerable<T>`
(und damit auch `IOrderedEnumerable<T>`) ist keine linq-Methode erreichbar (`TC008`), weil die Methoden an `Query<T>`, `List<T>` und `T[]`
hängen und `class extends IEnumerable<T>` nicht geht (`E3001`). Die Benchmarks liegen unter `tests/bench` (nicht `tools/bench`), beschrieben
in `docs/BENCHMARKS.md`. Die Warnungen generierter Markup-Skripte: festgehalten in `docs/spec/FORGE_SERVE.md`.

**Frage dazu:** Sollen Erweiterungen auch für Interfaces gehen (`class extends IEnumerable<T>`), damit linq dort hängt?

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"Interfaces erweiterbar"**

**Umgesetzt** (23.12.2026, SPEC 5.5.2): siehe "Nachtrag 23.12.2026 (spark 4)", "Interfaces erweiterbar".

**Umgesetzt (Aufräumen nach dem C#-Ausbau, 22.12.2026):** `images/old-icons/` bleibt. Entfernt sind die letzten Rückfälle auf .NET im Code: ember
sucht kein `forge.dll` mehr, um es über `dotnet` zu starten (`tools/ember/standard.fire`); forge bietet `FIRE_VM_ENGINE=dotnet` nicht mehr an
und lehnt es nicht mehr ab - die Variable wird nicht mehr gelesen (`native/forge/build/cvm.c`, vorher der Hinweis "or set FIRE_VM_ENGINE=dotnet"
und die Meldung `unported: FIRE_VM_ENGINE=dotnet`); der Hilfetext von forge nennt `forge` statt `fire.Compiler` (`native/forge/tools/usage.inc`);
die Kommentare in `native/vm/vm_devhost.c` und `native/vm/tests/run.sh` nennen, was es heute gibt. Sonst ist am Verhalten nichts geändert.
**Nicht angefasst:** die Kommentare, die an einer C- oder fire-Stelle ihre C#-Herkunft nennen ("port of src/fire.Compiler/Parser.cs", "as the C#
spark") - rund 750 Zeilen in 270 Dateien unter `native/`, `packages/`, `tools/`, `tests/`; die erzeugten Kopfzeilen "Generated by fire.Native" /
"Generated by fire.Compiler" (an ihnen erkennt forge seine eigenen Dateien wieder, `tests/linkage/esp8266-project`); `tests/bench/compare` misst
C# weiter als eine der Vergleichssprachen (`dotnet build`, nur wenn installiert); `.gitignore` ist noch die Vorlage von Visual Studio.
**Dokumente:** was für Benutzer geschrieben ist, beschreibt den heutigen Stand (`docs/tools/projects.md`, `git.md`, `notes.md`, `templates.md`,
`spark-mcp.md`, `forge.md`, `docs/packages/README.md`, `docs/ai/assistant.md`, `docs/devices/README.md`); die Entwurfs- und Protokolldokumente
(`docs/spec/NATIVE_BACKEND.md`, `STACKTRACE.md`, `FORGE_C.md`, `VM_C.md`, `VM_SPIKE.md`, `UI_PLATFORM.md`, `NATIVE_SPLIT.md`, `PLUGINS.md`,
`THREADING_DESIGN.md`, `NATIVE_DEBUG_PROTOCOL.md`, `EMBED.md`, `BYTECODE.md`, `ROADMAP.md`, `ROADMAP_TASKS.md`, `ROADMAP_EXPRESSIONS.md`) haben
oben einen Vermerk "Stand 22.12.2026", der sagt, dass die genannten C#-Dateien Geschichte sind und wo der Code heute steht; ihr Text ist nicht
Zeile für Zeile umgeschrieben (er ist das Protokoll des Wegs). Verweise auf `fire.Benchmarks` zeigen auf `tests/bench` und
`tests/bench/compare/run.sh`.

### Nachtrag 22.12.2026 (5): Überladungen, Nacharbeit

**Fragen** (fünf Entscheidungen, die die Umsetzung der Überladungen selbst getroffen hat): (1) Ein Lambda über `any` an Überladungen, die
sich nur in der Lambda-Signatur unterscheiden, wirft und verlangt einen Cast. (2) Ausnahme zu "Cast verlangen": deklarieren die Überladungen
an einer Stelle nur einen Array-Typ, geht ein untypisiertes Array weiter dorthin (sonst brach `new ToolPath(entry[0], entry[1], entry[2])`
im Grafik-Paket). (3) `generic X` rangiert direkt hinter dem exakten Typ, vor den Interfaces. (4) Arrays von `any`, `class`, Lambdas oder
Zahlen mit Einheit haben eine Signatur, aber keinen Laufzeittest, und rangieren wie `any[]`. (5) Eine Methodenreferenz direkt in einen
lambda-überladenen Aufruf (`S.L(S.Twice)`) bleibt `TC038`. Dazu: `S.A([true])` bei `A(int a[])` und `A(string a[])` geht an `string[]`,
weil auch `string s[] = [true]` zu Text umwandelt; soll ein überladener Aufruf strenger sein?

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"Zu den Überladungen:

Zu 2: Untypisiert zu typisiert sollte doch generell nicht ohne cast gehen. Sind die stellen im grafikpaket so komplex?
4: Die sollten definitiv zur Laufzeit getestet werden, wenn sie nicht zur compilezeit bewiesen wurden.
5: Hatten wir nicht definiert, dass wir automatisch lambdas aus methodenreferenzen machen?

Die Sache mit dem bool[] in int[] oder string[] wirft folgende frage auf: wie ist das mit der varianz? darf das überhaupt? Sonst müsste das ja
zur compilezeit oder spätestens laufzeit knallen, wenn es nicht gecastet wurde."**

Stand: nicht gebaut. Gemessen dazu: die Stelle im Grafik-Paket ist eine Zeile (ein Cast `entry[2]!float[]` genügt). Eine Methodenreferenz
geht an eine einzelne Methode (`S.One(S.Twice)`), nicht an eine überladene (`TC038`). Ein `bool[]` in einer Variablen geht weder in `int[]`
noch in `string[]` (`TC001`, Arrays sind invariant); nur ein Literal wird von seinem Ziel typisiert, und ein `string`-Ziel wandelt dabei jedes
Element in Text um (`string s[] = [true]`, `string s[] = [1, 2]`, ohne Warnung; ein einzelner Wert `string one = true` warnt `TC034`).

**Vorschläge dazu:** (2) die Ausnahme fällt weg, die Zeile im Grafik-Paket bekommt den Cast; (4) Laufzeittest für diese Arrays, zusammen mit
der vollen Lambda-Signatur zur Laufzeit; (5) eine Methodenreferenz wählt die Überladung, auf deren Lambda-Typ ihre Signatur passt (mehrdeutig:
`TC056`); Literale: in einem überladenen Aufruf wird ein Literal immer zuerst nach seinen Werten typisiert (`S.A([true])` ist `TC002`), und
ein Literal mit `string[]`-Ziel nimmt entweder nur Strings (streng) oder wandelt weiter um und warnt `TC034`.

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"Zu 2: Machen wir so.
4: Alles klar, einverstanden.
5: Sehe ich auch so, danke!

Ah verstehe. Ich bin da auch für die strenge Variante. Das fremde Literal ließe sich ja per copy-cast wandeln, wenn der user das möchte."**

Stand: nicht gebaut, in Arbeit.

**Umgesetzt** (22.12.2026; SPEC 5.4.3, 1 und 2.4, [ARRAY_OVERLOADS](spec/ARRAY_OVERLOADS.md) Abschnitt 7, BYTECODE.md Stufe 4):
(2) Die Ausnahme ist weg: ein Array ohne Elementtyp passt nur auf eine `any[]`-Überladung, immer. Die Zeile im Grafik-Paket hat den Cast
(`new ToolPath(entry[0], entry[1], entry[2]!float[])`); sonst brauchte kein Projekt eine Änderung. Das gecastete Array wird am Aufruf als
der Parameter typisiert, auch wenn die übrigen Argumente `any` sind. (4) Arrays vom Rang 1 tragen die Einheit ihrer Zahlen, die Typargumente
ihrer Objekte, den Lambda-Typ ihrer Lambdas und `class` (`new class[n]` bleibt ein Array ohne Elementtyp, die Pakete `linq` und `json`
benutzen es als Ablage für jeden Wert; erst die Deklaration `class cs[]` typisiert); die Laufzeit prüft danach, wo die Typprüfung es nicht bewiesen hat (Wahl der
Überladung, Speichern, Cast, `is of`). `float:m a[]` neben `float:s a[]`, `List<int> a[]` neben `List<string> a[]` und
`int lambda<int> a[]` neben `string lambda<string> a[]` sind damit Überladungen und nicht mehr `E4000`. `E4000` bleibt: die Breite einer
einzelnen Zahl oder einer Zahl in einem Typargument, die Einheit in einem Array von Arrays (`float:m a[][]`). Die volle Lambda-Signatur zur
Laufzeit steht unter Nachtrag (3). (5) Eine Methodenreferenz wählt die Überladung, auf deren Lambda-Typ ihre Methode passt (`S.L(S.Twice)`),
bei einer überladenen Methode das Paar, das passt; passen mehrere: `TC056`, keine: `TC038`. Literale: in einem überladenen Aufruf wird ein
Literal mit Werten zuerst nach seinen Werten typisiert (`S.A([true])`, `S.A([1.5])` bei `A(int a[])` und `A(string a[])`: `TC002`); ein
Literal mit `string[]`-Ziel nimmt nur Strings (`string s[] = [true]`, `string s[] = [1, 2]`: `TC001`, als Argument `TC002`, Lax und Strict;
die Meldung nennt `copy!string[] [...]`). Die Laufzeit hält dasselbe: ein Array ohne Elementtyp mit anderen Werten wird nicht als `string[]`
typisiert. Der Copy-Cast wandelt um: `copy!string[] [1, true]` ist `["1", "True"]` (vorher warf der typisierte Copy bei einem Wert, der kein
String ist). `float g[] = [1, 2]` bleibt, ein einzelnes Element (`s[0] = 5`) wird weiter umgewandelt. In den Projekten des Repos gab es keine
solche Stelle; drei Testfälle wurden angepasst. Fälle: `native/5661`, `5671`, `5674`, `5678`, `types/3222`, `3225`-`3227`.

**Umgesetzt (Konstruktoren, zu Nachtrag 22.12.2026 (6))** (22.12.2026): `construct(int lambda<int> f)` neben
`construct(string lambda<string> f)` sind Überladungen (vorher `E4000`). Die Typprüfung wählt nach den Typen des Lambdas, der
Lambda-Variablen oder der Methodenreferenz, und das `new` trägt die Wahl als bindenden Hinweis; über `any` wählt die Signatur, die das Lambda
trägt. Ein Lambda ohne Typen über `any` (`any u = x => x`) kann nicht wählen: der Aufruf wirft und verlangt den Cast. VM und nativer Code
gleich; auch `: base(f)` einer abgeleiteten Klasse wählt nach dem Lambda. Fall: `native/5673`.

### Nachtrag 22.12.2026 (4): `is temporary`, Verfeinerungen

**Fragen** ([IS_TEMPORARY](spec/IS_TEMPORARY.md) Abschnitt 4): (1) Zählt ein frisches Argument (`f(new X())`) auch als temporär? (2) Werte
ohne Besitzer (Zahlen, Strings): Compilerfehler, wo der Typ bekannt ist, und `false` hinter `any`, oder immer `false`? (3) Soll stattdessen
`try x.TakeTo(obj)` auch Temporäre des Aufrufers nehmen (Vorschlag: nein)?

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"Verfeinerungen zu is temporary:
1: frische argumente sollten eigentlich im lokalen scope landen und werden schon von try take genommen. "is temporary" wäre da false. Haben
wir schon "is local" (wäre da true) und "is global"? (wieder false)

2: So würde ich es machen. Compile error wo der typ bekannt ist, hinter einem any ergibt die prüfung false.

3: Das würde ich schon durchaus so bauen. also dass try take auch temporaries mitnimmt."**

`is local` und `is global` gibt es heute nicht (die Besitz-Tests sind `is from`, `is under`, `is alive`, SPEC 6).

**Nachfrage:** Sollen `is local` (wahr, wenn ein Scope des laufenden Aufrufs den Wert besitzt: eine lokale Variable, ein frisches Argument)
und `is global` (wahr, wenn der globale Scope ihn besitzt) zusammen mit `is temporary` gebaut werden?

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"Beide mitbauen"**

**Umgesetzt (23.12.2026, `is temporary`, `is local`, `is global`, `try` nimmt Temporäre):** `x is temporary` ist wahr genau für einen Wert,
der den Anweisungs-Temporären eines Scopes gehört - des laufenden oder eines Aufrufers (ein frischer Empfänger `[3, 1, 2].Keep()`, das
Ergebnis eines Aufrufs als Empfänger). Ein frisches Argument ist nicht temporär (es gehört dem Aufruf: `x is local`). `x is local` und
`x is global` fragen dasselbe wie `x is from local` und `x is from global`. Werte ohne Besitzer (Zahl, `bool`, `char`, Text, Enum-Wert): der
Fehler `TC060`, wo der Typ bekannt ist; hinter `any` ist der Test `false`. (`is from local`/`is from global` melden wie bisher nichts.)
`try x.TakeTo(obj)`, die anderen `try x.Take...` und `try take x` nehmen außer dem, was dem laufenden Aufruf gehört, auch einen
Anweisungs-Temporären und geben `true`. VM und nativ (gcc, tcc) antworten gleich; Bytecode `IsFrom 5`, Feature-Stufe 6 (`OwnerTests`).
Fälle: native/5681, types/3235. Beschreibung: [SPEC](spec/SPEC.md) 2.2 und 6, [IS_TEMPORARY](spec/IS_TEMPORARY.md) Abschnitt 6,
[Ownership](language/13-ownership.md#testing-the-owner).

### Nachtrag 22.12.2026 (3): `is temporary`, `Linq.Repeat`, offene Punkte der Typisierung, Prüfungen von spark, Typen in Solutions

**Fragen:** Zu linq: ein frischer Empfänger (`[3, 1, 2].OrderBy(...)`) gehört den Temporären der Anweisung beim Aufrufer; das `Query` hält ihn
in einem Feld, und beim `return` wandert er mit (SPEC 2.1, die Regel steht seit 13.11.2026 in der SPEC); `try x.TakeTo` erkennt ihn nicht.
`Linq.Repeat` ist nicht `public`. Zur Typisierung: (1) Soll die Laufzeit die volle Signatur eines Lambdas kennen (heute nur die Zahl der
Parameter)? (2) Breite und Einheit im Typargument (`List<byte>` ist zur Laufzeit `List<int>`). (3) Constraints werden per Name verglichen;
dazu Constraints auf Methodenebene für `T[]`-Erweiterungen. (4) TC019 meldet `return f()` in einer `undefined`-Methode nicht; richtig so?
(5) Die übrigen Ausnahmeregeln der Typrelation. Zu spark: welche der neun Testbereiche von `fire.Testing` ohne Gegenstück portiert werden
(1 Bilder, 2 Explorer, 3 Hintergrundprüfung, 4 Git-Abgleich, 5 Plugin debuggen, 6 Vervollständigung, 7 Startprojekt, 8 Block- und
Mesh-Modell, 9 forge-Bericht).

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"Gab es die spec vorher schon? dann ist das von mir aus erstmal okay. Dann sollten wir aber
is temporary einbauen, um andere fälle abfangen zu können.

Linq-Repeat sollte dann auch public werden.
Fragen zur typisierung:
1: Ja, das ist nötig.
2: Das müssen wir noch angehen.
3: ja, lass uns das bitte angehen.
4: einen wert sollte man nicht returnen können, wenn die methode undefined ist.
5: Kannst du mir den rest zusammenstellen?

Die spark-Punkte 1,2,4,5,6,7,8 und 9 müssen wir auch angehen. Was sind die Hintergrundprüfungen genau?

Außerdem habe ich noch das Problem, dass spätestens in Solutions mit mehreren Projekten in spark nicht mehr alle Typen erkannt werden. Der
code-editor bemängelt dann einiges, was beim build kein problem ist. das problem könnten auch scripts in unterordnern oder sowas sein. ich
habe das nicht im detail getestet.
Wenn man die spark-solution lädt, findet man solche stellen, meine ich."**

Stand: `Linq.Repeat` ist `public` (22.12.2026). Vorschlag zu `is temporary`: [IS_TEMPORARY](spec/IS_TEMPORARY.md) (gebaut am 23.12.2026, siehe
Nachtrag (4)). Die Zusammenstellung zu Punkt 5: [TYPE_RELATION_EXCEPTIONS](spec/TYPE_RELATION_EXCEPTIONS.md). Die Punkte 1 bis 4
der Typisierung sind eingereiht (nach den Überladungen), die Prüfungen von spark und die Typen in Solutions sind in Arbeit.

**Umgesetzt (23.12.2026), Punkt 2 der Typisierung** ("Das müssen wir noch angehen"): Eine Zahl als Typargument behält zur Laufzeit Breite und
Einheit. Der Text des Typarguments trägt sie (`byte`, `int[16]`, `float[32]:m`; Feature-Stufe 7, BYTECODE): `List<byte>` ist kein `List<int>`
mehr - für `is of`, den Cast, einen Parameter und die Wahl der Überladung (`F(List<int>)` neben `F(List<byte>)` ist kein E4000 mehr). Was über
`any` in ein `T` eines solchen Objekts kommt, muss in die Breite passen (die `ArgumentException` der geprüften Wandlung; ein `float` wird auf
`float[32]` gerundet; die Einheit wird vorher angepasst). VM und nativer Code stimmen überein (Fall `native/5682`). Geblieben: Ein schmales
Array oder ein Puffer ist als Aufzählung weiterhin auch eine der einfachen Art (`byte[]` ist `IEnumerable<byte>` und `IEnumerable<int>`; `T`
ist `out`) - ein `List<byte>` dagegen ist kein `IEnumerable<int>`; `new T[n]` in der Klasse bleibt ein Array der einfachen Art; die Breite der
Zahlen eines Arrays in einem Typargument (`List<int[8][]>`) kennt die Laufzeit weiter nicht (bleibt E4000).
Dazu gehört: Der Typprüfer vergleicht die Breite jetzt auch (`List<int> l = new List<int[16]>()` ist `TC001`, vorher ging es durch); `int[64]` und
`float[64]` sind die einfache Art. Das `T` von `class extends T[]`, eines `T a[]` und eines `IEnumerable<T>` ist der Elementtyp des Arrays mit
Breite und Einheit (Puffer: `byte`, nicht mehr `int`; `float:m a[]`: `float:m`, vorher unbekannt): `bytes.ToList()` ist zur Laufzeit ein
`List<byte>`, `ints.ToList()` über eine generische Methode ein `List<int>` (vorher `List<int : any>`). `T is of int` fragt nach der Art und bleibt
für jede Breite wahr. Folge für `linq`: `T Sum()` ist an die Breite gebunden - `[200, 100]` als `byte[]` wirft bei `Sum()` ("300 does not fit
'byte'"), `Sum(b => b!int)` summiert breit. `x is of List<float:km/h>` (zusammengesetzte Einheit im Typargument) wird jetzt gelesen. Fälle
`native/5682`, `types/3236`.

**Umgesetzt (23.12.2026), Punkt 3 der Typisierung** ("ja, lass uns das bitte angehen"): Bedingungen an Typparametern vergleicht der Typprüfer mit
der Typrelation statt nach Namen. In der Bedingung steht ein ganzer Typ (`is of IEnumerable<int>`, `is of int[]`, `is of List<int>`, ein anderer
Typparameter: `where B is of A`), und das Argument zählt ganz: `B<float[]>` erfüllt `where T is of float` nicht mehr. Ein Typparameter als Argument
erfüllt, was seine eigenen Bedingungen sagen: `new B<U>()` in `class W<U> where U is of float` geht jetzt. Geprüft wird bei `new` (wie bisher), neu bei
Basisklassen und -interfaces (`class X : D<string>`) und beim Aufruf einer generischen Methode, mit geschriebenen Typargumenten
(`M.Pick<string>("x")`) und mit gefundenen (`M.Pick("x")`, vorher erst zur Laufzeit); hinter `any` prüft weiter die Laufzeit. Constraints auf
Methodenebene für `T[]`-Erweiterungen: `public float Total() where T is of float` in `class extends T[]`; der Aufruf auf einem `string[]` ist ein
Übersetzungsfehler. Alles ist `E4013`, in Lax und Strict; die Meldung nennt jetzt die Bedingungen. Geblieben: `int` erfüllt `is of float` nicht, eine
Klasse ohne Typargumente (`is of List`) nimmt jede. Die Laufzeit prüft nichts Neues; Bedingungen, die sie nicht ausdrücken kann (Arrays, Lambda-Typen,
ein anderer Typparameter), prüft nur der Typprüfer. Offen und als Vorschlag beschrieben: [CONSTRAINTS](spec/CONSTRAINTS.md). Fälle
`types/3239`-`3242`, `native/5683`. Dabei gefunden und behoben (nicht durch die Constraints entstanden): nativ warf `new List<Group<T>>()` in einer
generischen Klasse beim ersten `Add` ("An element of an array of Group<any> must be of type Group<any>"); das Array in der Liste hat jetzt wie in der
VM den Elementtyp des Objekts (`Group<P>`), Fall `native/5684`.

**Nachtrag des Besitzers zu den Prüfungen von spark, 22.12.2026** (wörtlich): **"Wichtig ist, dass wir bei den Tests die fehlenden Features
nachliefern, statt sie zu entfernen. Nur wenn es keinen sinn macht, sollten wir es evtl nochmal absprechen."**

**Nachfrage:** Soll auch die Hintergrundprüfung (Punkt 3, `BackgroundCheckTests`: Entprellen und Abbrechen, `CheckGate`, `EditLog`,
`DeclarationShape`, gemerkte Ergebnisse) portiert werden?

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"Punkt 3 auch portieren, nach dem Typen-Problem. Entprellen muss natürlich nicht 2x
getestet werden."**

Stand: eingereiht nach dem Auftrag "Typen in Solutions".

**Umgesetzt (Typisierung, Punkte 1 und 4, 22.12.2026):** (1) Ein Lambda trägt zur Laufzeit die Typen seiner Parameter und seines
Ergebnisses: die, die es deklariert oder von seinem Ziel bekommen hat, bei einer Methodenreferenz die der Methode; das Ergebnis eines
Lambda-Literals ist, was die Typprüfung für seinen Rumpf weiß (Zahl, `bool`, `char`, `string`, Klasse, Enum). `a is of (int lambda<int>)`,
der Cast `x!(R lambda<P>)`, das Speichern in eine Lambda-Deklaration, Typargumente (`List<int lambda<int>>` ist kein
`List<string lambda<string>>`) und die Wahl der Überladung über `any` prüfen damit die Signatur: jeder Parameter muss nehmen, was die
Deklaration übergibt, und das Ergebnis muss sein, was die Deklaration nennt (ein `int` für `float`, eine abgeleitete Klasse, alles für `any`
und `undefined`). Ein Lambda ohne Typen passt weiter auf jeden Lambda-Typ seiner Parameterzahl (Entscheidungen vom 21.12.2026 (5) bis (7));
ein Ergebnis, das das Lambda nicht kennt (ein Array, ein Wert vom Typ `any`, ein Block ohne Wert), wird wie bisher beim Aufruf geprüft.
Neu sichtbar: ein Lambda mit bekanntem falschem Ergebnis wirft schon beim Speichern oder Casten ("The lambda gives 'string', its declaration
'int' ..."), nicht erst beim Aufruf. SPEC 4.3 "A lambda at run time", TYPES, BYTECODE.md; Fälle `native/5672`, `5673`. (4) `return` mit
einem Wert in einer Methode, die `undefined` deklariert ist, ist der Fehler `TC003`, in Lax und Strict, auch wenn der Ausdruck nichts
liefert (`return 5`, `return f()`). Dasselbe gilt für die `return`-Anweisung eines Block-Lambdas, das für ein `undefined lambda<...>`
geschrieben ist; ein Ausdrucks-Lambda (`x => x * 2`) und ein Lambda-Wert anderen Typs passen weiter in ein `undefined lambda`
(Entscheidung vom 21.12.2026 (7)). Angepasst: eine Zeile im Paket `linq` (`ForEach`), drei Testfälle; für die Lambda-Signatur fünf Testfälle (Meldung und Ort des Fehlers). Fälle: `types/3229`, `3230`.
Offen bleiben die Punkte 2 (Breite und Einheit im Typargument) und 3 (Constraints).

**Umgesetzt (Typen in Solutions, 22.12.2026):** Gemessen mit einem Treiber, der eine Solution öffnet wie spark (Plan, `project` je Projekt, `diagnose`
je Quelle, `checkProject` je Projekt) und mit `forge build --check` vergleicht. Die Solution von spark (8 Projekte, 193 Quellen): vorher stand in jedem
Dokument der App nur der Syntaxfehler einer Markup-Datei einer Bibliothek (`ext/circuit/samples/*.biscuit` als fire-Text gelesen - die 169 Warnungen
des Builds fehlten), ohne diese Datei 2545 Fehler, die der Build nicht hat (`Unknown identifier 'SparkApp'`, `'base(...)' is only valid in a class with
a base class`: die `.fxml` des Projekts als fire-Text, das Dokument darauf allein analysiert), dazu 35 `TC002` an `new Resource("...")`; nachher 0.
`packages/Packages.firesln` (62 Projekte, 306 Quellen): 269 (`diagnose`) und 236 (`checkProject`) vorher, 0 nachher. Die Ursachen, alle in
`forge serve` ([FORGE_SERVE.md](spec/FORGE_SERVE.md), "Die Dateien eines Projekts sind die des Plans"): (1) erzeugende Quellen (`.fxml`, `.biscuit`)
in den Dateilisten wurden nicht erzeugt; (2) keine Ressourcentabelle; (3) die Symbole des Projekts (`settings.defines`) fehlten für `#if` - spark
schickt sie jetzt (`defines`); (4) `#include` einer Quelle des Projekts zählte doppelt (Skripte in Unterordnern); (5) ein Projekt, das selbst eine
Standardbibliothek ist, bekam sie über ein installiertes Paket ein zweites Mal; (6) `checkProject` band Markup gegen erzeugte Skripte statt gegen das
Markup; (7) die Dateien eines Projekts wurden einmal gelesen und nie wieder (gespeichert und geschlossen: die anderen Dokumente sahen den alten Text) -
sie folgen jetzt dem Datenträger, und spark nimmt die Diagnosen an, die der Server danach von selbst schickt. Geprüft von
tests/ide/serve-project-generated, -resource, -defines, -include, -disk und tests/ide/serve-check-own-prelude. Offen: der Build nennt bei Warnungen
keine Datei, und die Warnungen in erzeugten Skripten (47 in `fire-ui`) zeigt nur der Build.

**Umgesetzt (Prüfungen von spark, 22.12.2026):** Die Bereiche 1, 2, 4, 5, 6, 7, 8 und 9 von `fire.Testing` (Stand `82101ed8`) sind als
fire-Tests portiert; jede Prüfung trägt ihren deutschen Titel als Meldung ihrer Zusicherung. Zum Vorgehen die Vorgabe des Besitzers
(wörtlich): **"Wichtig ist, dass wir bei den Tests die fehlenden Features nachliefern, statt sie zu entfernen. Nur wenn es keinen sinn macht,
sollten wir es evtl nochmal absprechen."** Was dem fire-spark hinter einer Prüfung fehlte, ist deshalb gebaut, und Abweichungen, die Fehler
waren, sind behoben. Je Bereich (C#-Prüfungen → fire-Tests; gebaut; gefundene Fehler):

* **6 Vervollständigung** (64 → `CompletionTests`, 8 Tests der Services gegen `forge serve`, und `ContextWordTests`, 2 Tests von `ui.code`):
  gebaut die Färbung der Kontextwörter (`is`, `of`, `from`, `under`, `alive`, `where` nur dort, wo sie Wörter sind); Fehler: die Felder von
  `ServeFile` waren nicht `public` (die Includes eines Dokuments warfen).
* **2 Explorer** (24 zu Filter, `PathTo` und verborgenen Einträgen → `ExplorerTreeTests`, 5 Tests, und `ExplorerToolbarTests`, 3 Tests):
  gebaut das Filterfeld, *Sync with Active Document* und *Show All Files* samt `ExplorerTree` in den Services. Die übrigen Prüfungen der Datei
  (Ordner der Projekte) gehören zum Plan von forge und haben dort ihre Tests.
* **4 Git-Abgleich** (75 → `GitSyncTests` 3, `PlanRefreshTests` 3, `TextDiffTests` 2 Tests der Services, `DiskSyncTests` 8 Tests der
  Fenster): gebaut `TextDiff` und *Show Diff* in der Rückfrage nach einer Änderung auf der Platte, die Dateien eines neuen Ordners (*Show
  Files* im Git-Fenster), die Ablehnung von *Ignore* außerhalb des Repositorys, im `PlanClient` die Obergrenze des Wartens (`MaxDelay`), das
  Anhalten, solange git arbeitet (`Hold`), und der langsame Takt großer Solutions. Fehler: ein Dokument blieb als geändert markiert, wenn
  seine Datei unverändert zurückkam; nach einem Pull wurde der Plan zweimal geladen; `Generators.Poll` durchsuchte in jedem Zyklus bis zu
  sechs Ordner (200 ms je Zyklus bei 20000 Dateien). Zwei Prüfungen haben kein Gegenstück (die Option von libgit2, neue Ordner nicht
  zusammenzufassen: `git status` fasst immer zusammen).
* **7 Startprojekt** (30 → `StartCleanTests`, 4 Tests der Services, und `StartProjectTests`, 3 Tests der Fenster): gebaut `StartTarget`
  und `ProjectClean`. Fehler: mit offener Solution startete auch ein loses Skript das Startprojekt (anders als dokumentiert); *Remove from
  Solution* ließ `startup` stehen; *Clean* löschte `bin/` und `obj/` ohne Blick hinein, und `IO.Directory.Delete` leerte über einen
  Link das Ziel des Links (jetzt geht nur der Link; Datenverlust).
* **1 Bilder** (25 → `PixelCanvasTests`, 3 Tests der Fenster): gebaut die Leinwand von `spark.pixel`
  (`PixelImage`, `ImageCodec`, `PixelCanvas`) mit Linie, Rechteck, gefülltem Rechteck, neuer Größe, Palette oder Echtfarbe, je ein
  Undo-Schritt. Fehler: der Editor vertauschte Rot und Blau, schrieb PNG-Bytes in eine `.bmp` und verlor die Palette eines Bildes.
* **8 Block- und Mesh-Modell** (38 und 44 → `F4BlocksModelTests`, 5 Tests, und `F4MeshModelTests`, 6 Tests; die Modelldatei über
  forge, glTF über `forge model`): gebaut im Mesh-Modell die Operationen auf Ecken und Kanten (`Edges`, `SplitEdge`, `SplitFace`,
  `DeleteVertices`, `DeleteEdges`, `Weld`, `Merge`, `FaceFromVertices`, `RemoveColor`, `RemovePart`, Spiegeln ohne Kopie, die Entfernung
  eines Strahls), im Block-Modell `VisibleFaceCount`. Fehler: die Pose eines Teils ohne Schlüssel enthielt undefinierte Zahlen, und
  `PoseMatrices` verlor seine Matrizen. Offen: der CAD-Editor hat noch keinen Ecken- und Kantenmodus, der diese Operationen anbietet.
* **9 forge-Bericht** (33 → `ForgeReportTests`, 4 Tests der Services, und `ForgeOverlayTests`, 1 Test der Fenster): gebaut
  `BuildResult.Ended` und `Projects`, `CancelGrace`, SIGTERM zusätzlich zur Zeile `cancel`; `Process.KillTree` beendet unter Linux auch die
  Kinder, die `/proc` nennt. Fehler: ein Build, dessen forge nicht startet, endete nie; ein nach der Frist getötetes Skript ließ seine
  Werkzeuge zurück, die die Pipes offen hielten (der Build endete nie); Felder von `ForgeEvent` und `Diagnostic.Project` waren nicht
  `public`. Die Prüfung des Schreibers (`LogBlock`) gehört zu forge (`native/forge/tools/report.c`).
* **5 Plugin debuggen** (23, davon zehn nur für den Fall, dass ein Build oder eine Sitzung scheitert → `DebugModulesTests`, 3 Tests der Services; Linux mit gcc): ein echtes Plugin nativ und in der VM, eine
  statische Bibliothek, Profil und Pause; nichts fehlte.

Zum Absprechen bleiben: die Kopien für `--overlay` werden vor dem nächsten Build und beim Schließen gelöscht (im C#-spark gleich nach dem
Build); eine gelöschte Solution bleibt mit ihrer Meldung im Explorer stehen (im C#-spark wurde sie geschlossen); `KillTree` über `/proc`
gibt es nur unter Linux. (Seit 24.12.2026: die Kopien werden gelöscht, sobald der Build endet, die gelöschte Solution wird geschlossen.)

**Umgesetzt (Hintergrundprüfung von spark, Bereich 3, 23.12.2026):** `BackgroundCheckTests` (66 Prüfungen; das Entprellen, 4 davon, prüft
`FakeServeTests.Debounce` bereits und ist nicht ein zweites Mal getestet) ist portiert: `BackgroundCheckTests` (6 Tests gegen den
nachgestellten Server), `EditLogTests` (3), `DeclarationShapeTests` (2), `CheckServeTests` (4 gegen `forge serve`) in den Services und
`BackgroundCheckAppTests` (3) im Fenster. Gebaut, weil es dem fire-spark fehlte:

* **Reihenfolge der Analysen** (`CheckGate`): die Prüfung der Projekte wartet, solange eine Analyse eines Dokuments fällig oder unterwegs ist
  (vorher lief sie daneben); `Waiting` zählt, was wartet.
* **Jedes Projekt einer Solution** wird im Hintergrund geprüft, über die Solution und mit seinem Namen (`ProjectNames`); vorher nur das
  Startprojekt, die Fehler nicht geöffneter Dateien der anderen Projekte standen nicht in der Fehlerliste. Das Ergebnis eines Projekts ersetzt
  nur, was dieses Projekt vorher meldete; Probleme des Plans stehen bei der Projektdatei des Projekts.
* **Schließen eines Dokuments** startet die Prüfung der Projekte neu (vorher verschwanden die Fehler der geschlossenen Datei bis zur nächsten
  Änderung).
* **`EditLog`**: ein Ergebnis für den Text von eben wird dort gezeigt, wo sein Text jetzt steht (Zeilen und Spalten durch die Änderungen
  getragen); nach einem Neustart des Servers wird es verworfen.
* **`DeclarationShape`**: die Projekte werden nur neu geprüft, wenn sich geändert hat, was die anderen Dateien von einem Dokument sehen
  (Deklaration, Signatur, Feld, `#import`) - Tippen in einem Funktionsrumpf prüft kein Projekt mehr (vorher nach jeder Pause das
  Startprojekt). Eine Datei, die ein anderes Programm schreibt und die nicht offen ist, startet die Prüfung der Projekte ebenfalls
  (`PlanClient.OnSource`).
* `OnFailed` (eine gescheiterte Analyse wird gemeldet, nicht als Ergebnis geliefert) und `DeliverSuperseded`.

Offen, weil es `native/forge` betrifft: die Anfrage `diagnose`, mit der spark seine Analysen holt, fragt die gemerkten Ergebnisse des Servers
nicht ab (nur die vom Server selbst geschickten Diagnosen tun es); die anderen offenen Dokumente analysiert der Server nach jeder Änderung
selbst neu, auch nach einer in einem Funktionsrumpf - dieselbe Regel wie `DeclarationShape` könnte ihm das sparen. Nicht portiert: die beiden Prüfungen von `FileTexts` (das Lesen der Dateien liegt beim Server) und die Prüfung
gegen sparks eigene `#if`-Regel (es gibt sie nicht mehr: der Server entscheidet für jede Konfiguration).

**Umgesetzt (`diagnose`, 24.12.2026):** `diagnose` fragt die gemerkten Analysen ab und legt seine dort ab; was zu analysieren ist, macht der Analysefaden, der Hauptfaden
antwortet inzwischen weiter ([FORGE_SERVE](spec/FORGE_SERVE.md#diagnosen)). Die gemerkten Analysen prüfen jetzt auch, was von der Platte kam (`#include`, Ressourcen,
Pakete) - vorher galten sie weiter, wenn sich eine solche Datei änderte. Weiter offen: jede Änderung eines Dokuments analysiert die anderen offenen neu.

### Nachtrag 22.12.2026 (2): drei Ausnahmeregeln der Typrelation

**Fragen** (aus der Liste der Sonderfälle, die die Umsetzung von Punkt 4 des Nachtrags 22.12.2026 gefunden und nicht geändert hat): (1) `any[]`
und `int[]` passen statisch in beide Richtungen; soll das wie bei `List<any>` streng werden? (2) `List<generic List>` und `List<List<int>>`
passen in beide Richtungen, weil fehlende innere Typargumente nicht verglichen werden. (3) `ISink<int> s = new Sink<any>()` wird abgelehnt,
obwohl die Varianz (`in T`) es erlaubt.

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"1: Das soll wie bei List<any> streng werden
2: generic List in List<int> soll einen cast brauchen
3: Das sollte korrigiert werden."**

Stand: noch nicht gebaut; eingereiht nach den Überladungen (dieselben Dateien der Typprüfung).

**Umgesetzt** (22.12.2026; SPEC 5.1, [TYPE_RELATION_EXCEPTIONS](spec/TYPE_RELATION_EXCEPTIONS.md) Regeln 1, 3, 12): (1) `any[]` und `int[]`
passen in keine Richtung: in der Typprüfung (`TC001`/`TC002`/`TC003`, Lax und Strict), beim Cast (`ints!any[]` wirft), bei `is of`
(`ints is of any[]` ist falsch) und zur Laufzeit beim Speichern und bei der Wahl der Überladung ("An array of int cannot be stored where an
array of any is declared: ..."). Ein `any[]` ist ein Array ohne Elementtyp; ein Literal wird für sein Ziel gemacht (`any xs[] = [1, 2]`),
`copy!any[] ints` macht aus einem typisierten Array eines ohne Elementtyp, `xs!int[]` typisiert eines. Angepasst: 11 Zeilen in den Paketen
`circuits` (10) und `machine` (1), an denen ein Native ein Array ohne Elementtyp liefert und die Methode `float[]` oder `int[]` zurückgibt
(Cast `!float[]`, `!int[]`), und sechs Testfälle. Ein Literal ohne gemeinsamen Elementtyp (`int a[] = [1, x]` mit `any x`) ist kein
`any[]`-Wert: es wird weiter für sein Ziel gemacht, die Laufzeit prüft die Elemente. Grenze: bei einem Array von Arrays (`any g[][]`) prüft die Laufzeit nur das äußere Array. Eine Schreibweise für
"ein Array mit beliebigem Elementtyp" gibt es nicht; ein solcher Parameter ist `any`, `class`, `IEnumerable<T>` oder `T a[]`. (2)
`List<generic List>` und `List<List<int>>` passen in keine Richtung; fehlende innere Typargumente werden auf jeder Tiefe verglichen (ein
Fehler in Lax und Strict, der Cast prüft zur Laufzeit). Auf oberster Ebene bleibt `generic List` in `List<int>` wie bisher: ohne Cast eine
Warnung in Lax mit Laufzeitprüfung, ein Fehler in Strict. (3) `ISink<int> s = new Sink<any>()` ist erlaubt, wo die deklarierte Varianz
(`in T`) es erlaubt; `ISource<int> s = new Src<any>()` (`out T`) und invariante Stellen bleiben Fehler. Fälle: `native/5675`-`5677`,
`types/3228`.

### Nachtrag 22.12.2026: Überladungen nach Elementtyp, Arrays von Arrays, Ergebnis eines `undefined lambda`, `List<any>`, Typargumente im Lambda-Rückgabetyp

**Fragen** (aus der Umsetzung von Nachtrag 21.12.2026 (7) und ARRAY_EXTENSIONS): (1) Die Überladungswahl nach dem Elementtyp eines Arrays ist
nicht gebaut (`F(int[])` neben `F(string[])` ist ein Fehler); einen Vorschlag schreiben? (2) Ein Array von Arrays (`int[][]`) trägt zur Laufzeit
keinen Elementtyp, `T` von `class extends T[]` ist dort `any`; sollen solche Arrays ihren Elementtyp tragen? (3) Das Ergebnis eines `undefined
lambda` zu benutzen warnt nur bei `var r = f()` (TC019), nicht bei `print(f())`/`return f()`; dort auch warnen? (4) Ein deklariertes `List<any>`
nimmt weiterhin eine `List<int>` (bestehende Regel, Ausnahme von der Invarianz); so lassen? (5) `List<int> lambda<int>` ist ein Syntaxfehler
(Typargumente im Rückgabetyp eines Lambdas); soll die Syntax das können?

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"1: Schreib bitte einen Vorschlag dazu. Wenn es beide Methodenköpfe gibt, müssen natürlich auch
beide arrays akzeptiert werden.
2: Ja, bitte. Das grid sollten wir korrigiert bekommen.
3: Ja, da sollten wir warnen. Der wert ist dann undefined.
4: Das sollten wir jetzt auch in angriff nehmen. Ich möchte möglichst wenig bis keine ausnahmeregeln
5: Ja, bitte."**

**Umgesetzt** (22.12.2026; Punkte 2 bis 5 - Punkt 1 ist ein eigener Vorschlag): (2) Arrays von Arrays, von Lambdas und von generischen Objekten
tragen zur Laufzeit ihren ganzen Elementtyp, in der VM und nativ: der Elementtyp eines solchen Arrays ist ein Eintrag der Tabelle der
Elementklassen (`g_arrClasses`), für ein Array von Arrays ein eigener (`int[]`, `Dog[][]`, `byte[]`), für eine generische Klasse mit ihren
Typargumenten (`List<int>`), für einen Lambda-Typ nach der Zahl seiner Parameter. `TypeArray` typisiert nach den inneren jetzt auch die äußeren
Ebenen; Opcodes und Format der Programmdatei sind unverändert (die Texte der Typargumente kennen neu `int[]`, `lambda/1` und `any`). Ein Speichern,
ein Cast (`x!int[][]`) und `is of int[][]` prüfen danach; ein inneres Array ohne Typ wird beim Speichern typisiert, wenn jedes Element passt (wie
ein Literal an einer Deklaration), ein falsch typisiertes ist die `ArgumentException` der Stelle. `T` von `class extends T[]` ist damit `int[]`
für ein `int[][]`, `List<int>` für ein `List<int>[]` und der Lambda-Typ für ein Array von Lambdas, für den Typprüfer und zur Laufzeit
(`grid.Where((int row[]) => ...)`, `int first[] = grid.First()`); der Rückfall auf `any` ist entfernt. Ebenso prüft ein Typargument, das ein
Array oder ein Lambda-Typ ist (`List<int[]>`, `Box<int lambda<int>>`), jetzt zur Laufzeit, was hineingeht. Nicht gebaut: Breite und Einheit der
Zahlen sind kein Teil von `T` (`int[8] g[][]` gibt `int[]`; TYPING 4.1 nennt kein Typargument mit Breite). (3) Das Ergebnis eines Aufrufs, der
nichts gibt, zu benutzen ist `TC019` an jeder Stelle, an der ein Wert steht (Argument, Operand, Initialisierer, Bedingung, Interpolation,
Element, Zuweisung, `return f()` einer Methode mit Ergebnis) - für ein `undefined lambda<...>` und für eine als `undefined` deklarierte Methode;
Warnung in Lax, Fehler in Strict wie bisher bei `var r = f()`, der Wert ist zur Laufzeit `undefined`. Nicht gemeldet: der Aufruf als Anweisung
und `return f()` einer Methode oder eines Lambdas, die selbst nichts geben. (4) `any` ist ein Typargument wie jedes andere: ein deklariertes
`List<any>` nimmt nur ein `List<any>` - im Typprüfer (TC001/TC002/TC003 mit dem Hinweis auf `generic List` und `IEnumerable<any>`), im Cast, in
`is of List<any>` und in jeder Prüfung zur Laufzeit, VM und nativ gleich. "Irgendeine Liste" ist `generic List`; lesend nimmt `IEnumerable<any>`
oder `IReadOnlyList<any>` jede Liste über die deklarierte Varianz (`out T`), ohne Sonderfall. Umgestellt: 13 Zeilen in 7 Dateien der Pakete (ui:
`ItemsSource`, `Items`, `Source`, `Rows()` sind `generic List`; data: `RelationMap.Items`; ai.agent, data.memory: Rückgaben, die wirklich
`List<any>` bauen) und die Fälle, die die Ausnahme benutzten. Die übrigen Sonderfälle der Typrelation sind im Bericht der Umsetzung aufgelistet
und nicht geändert. (5) Der Rückgabetyp eines Lambda-Typs ist ein ganzer Typ: mit Typargumenten (`List<int> lambda<int>`, `Dictionary<string,
int> lambda`), als Array (`int[] lambda<string>`), `generic List lambda<int>` und wieder als Lambda-Typ (`int lambda<int> lambda<string>`), in
Deklarationen, Typargumenten, im Cast `x!(List<int> lambda<int>)` und in `is of (...)`. Der Typprüfer prüft ihn wie geschrieben; zur Laufzeit
wird ein Lambda weiter nach der Zahl seiner Parameter erkannt, und die Prüfung des Ergebnisses beim Aufruf deckt nur Ergebnisse ab, die ein Name
allein sind. Dazu: `List<int> b = new List()` meldet nur noch `TC045`; `class extends List<Dog>` und `class extends List<int>` sind der Fehler
`E3198`; die Syntaxfehler um `generic X` und `class extends` haben eigene Codes (`E3187`-`E3198`); verschachtelte Typen drucken `List<generic
List>`; Attribut-Argumente drucken Typargumente ohne Leerzeichen. Fälle: `native/5652`-`5655`, `types/3213`-`3220`.

Vorschlag zu Punkt 1: [ARRAY_OVERLOADS](spec/ARRAY_OVERLOADS.md) (22.12.2026; gebaut am 22.12.2026, siehe **Umgesetzt (Punkt 1)** unten).

**Nachfragen** (ARRAY_OVERLOADS Abschnitt 6): (1) Umfang: Typargumente und Lambda-Signaturen gleich mit in die Signatur, oder zuerst nur
Arrays? (2) Mehrdeutiges Literal (`S.F([])`, `S.F([1, 2])` bei `int[]` und `float[]`): Compilerfehler oder die zuerst deklarierte Überladung?
(3) Ein untypisiertes Array über `any` in eine typisierte Überladung: annehmen, wenn jedes Element passt, oder nur in eine `any[]`-Überladung?
(4) Eine neue Feature-Stufe für die Deskriptoren (eine ältere VM lehnt neue Programme ab): in Ordnung?

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"1: Definitiv alles zusammen.
2: Bei leerem Literal sollten wir einen cast oder eine typisierte variable verlangen. Bei literalen mit werten würde ich folgendes vorschlagen:
Der tc leitet her ob die werte int oder float sind. (float: mit nachkommastelle, auch "1.0") Wenn das literal einen float wert enthält, ist es
ein float-array. sonst ein int-array. außerdem sollten wir überlegen, ob es ein defined array wird, wenn kein undefined enthalten ist.
3: Kannst du mir ein genaues beispiel geben? Ich bin mir unsicher, ob wir einen cast brauchen
4: Ja, das ist ok."**

**Umgesetzt (Punkt 1)** (22.12.2026; [ARRAY_OVERLOADS](spec/ARRAY_OVERLOADS.md) Abschnitt 7, SPEC 5.4.3 "The full type"): Die Signatur einer
Überladung ist der volle Typ jedes Parameters - Array mit Elementtyp in jeder Tiefe und Breite, Puffer, Typargumente (auch verschachtelt),
Lambda-Signatur, Einheit; `defined` gehört nicht dazu. `E4000` nur noch bei gleichem vollem Typ. Die Wahl nimmt die bestehende Typrelation;
hinter dem exakten Typ kommen `any[]`/`generic X`, dann ein Typparameter (`T a[]`, `List<T>`), dann Schnittstellen (mit Varianz), `class`,
`any`. Literale: mit Werten nach ihren Werten typisiert; `[]`, ein Literal, das den Elementtyp zweier Parameter annehmen könnte, und ein Lambda
ohne Parametertypen sind bei zwei gleich gut passenden Überladungen der neue Compilerfehler `TC056` (auch lax). Ein Array ohne Elementtyp über
`any` passt nur auf eine `any[]`-Überladung, sonst wirft der Aufruf und verlangt den Cast (`x!int[]`). Programmdatei: Feature-Stufe 4
(`FullTypeOverloads`; Deskriptor `Art\x07Signatur[\x08Probe]`, [BYTECODE](spec/BYTECODE.md)), sie deckt auch die Typargument-Texte und das
mehrstufige `TypeArray` des Baus von Punkt 2 ab; weil der Prelude solche Parameter hat, ist praktisch jedes Programm Stufe 4 (wie bei
den Stufen 2 und 3). VM und nativer Code werten gleich. Fälle `native/5657`-`5663`, `types/3221`-`3224`.
Im Bau entschieden, **vom Besitzer zu bestätigen**: (a) Was die Laufzeit nicht unterscheiden kann, bleibt `E4000` mit Begründung: die Breite
einer einzelnen Zahl und einer Zahl in einem Typargument (`List<byte>` neben `List<int>`), Einheit, Typargumente und Lambda-Signatur der
*Elemente* eines Arrays (`float:m a[]` neben `float:s a[]`). (b) Lambda-Signaturen: Methoden dürfen sich darin unterscheiden; die Typprüfung
wählt und der Aufruf trägt die Wahl bindend. Ein Lambda aus `any` kennt die Laufzeit nur an der Parameterzahl - unterscheiden sich die besten
Überladungen nur in den Typen des Lambda-Typs, wirft der Aufruf und verlangt den Cast (`f!(int lambda<int>)`). Konstruktoren, die sich nur so
unterscheiden, bleiben `E4000` (ein Konstruktoraufruf kann die Wahl nicht tragen). (c) Deklarieren die Überladungen an einer Stelle nur *einen*
Array-Typ (`ToolPath(int, bool, float[])` neben `ToolPath(PathKind, bool, float[])`), geht ein Array ohne Elementtyp weiter dorthin (es gibt
nichts zu wählen; sonst wären bestehende Aufrufe gebrochen). (d) `generic X` rangiert direkt hinter dem exakten Typ, vor den Schnittstellen
(nicht dahinter, wie Abschnitt 3 des Vorschlags sagte): so behalten bestehende Programme ihre Bedeutung.

Gemessen zu Punkt 2: die Typprüfung typisiert ein Literal mit Werten schon heute so (`[1, 2]` ist `int[]`, `[1, 2.5]` ist `float[]`).
Zur Überlegung "defined array": Vorschlag [DEFINED_LITERALS](spec/DEFINED_LITERALS.md) (22.12.2026, noch nicht gebaut; die offenen Punkte in
Abschnitt 6 entscheidet der Besitzer). Ein defined-Array gibt es schon (`defined int a[]`, SPEC 8.4.2); der Vorschlag betrifft nur, wann ein
Literal eines ist.

**Nachfragen** (DEFINED_LITERALS Abschnitt 6): (1) Literal mit typisiertem Ziel: entscheidet das Ziel, oder ist jedes Literal ohne `undefined`
ein defined-Array? (2) Für alle Elementtypen oder nur Werttypen? (3) `[x, y]` defined, wenn die Typprüfung beide als definiert kennt, oder
zählen nur Literale? (4) Bestehende Regel: `defined int d[] = b` verändert das Array `b` an Ort und Stelle; so lassen oder `copy!` verlangen?
(5) "Überladungen unterscheiden sich nicht allein durch `defined`" beibehalten?

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"1: Entweder entscheidet das ziel, oder wir kopieren konvertierend ins ziel. Ich bin dafür dass
das ziel entscheidet. letzteres sollten wir für ausnahmefälle über var ("var x = [1,2]; int[] y = x") können, aber warnen.
2: Ja, bitte für alle. sowohl bei arrays, als auch einzelnen membern
3: Ja, wir versuchen möglichst immer defined anzunehmen.
4: Das ist eine Katastrophe. B muss natürlich bleiben wie es ist. Wenn die kopie nichts verändert, kopieren wir implizit, sonst verlangen wir
explizit (defined array kopiert implizit in undefined array - umgekehrt nicht)
Klingt das stimmig? das ist ja ein ähnliches problem wie mit der varianz bei vererbten klassen
5: Das soll bleiben. Das wird sonst sehr undurchsichtig, da man die signatur kaum noch anhand des aufrufs herleiten kann. Einzelne werte
werden natürlich von defined nach undefined kopiert, wenn das nötig ist. siehe 4."**

Stand: noch nicht gebaut. Zu Punkt 4 ist die Rückfrage des Besitzers ("Klingt das stimmig?") beantwortet worden; offen ist, ob die implizite
Kopie auch bei der Übergabe an einen Parameter gilt (eine Methode, die ihr Array verändert, träfe dann die Kopie).

**Nachfrage des Besitzers** zu Punkt 2 (einzelne Werte): ob `var x = 5` nach einem `x = undefined` weiter als defined gilt. Gemessen (VM,
strict): geradeaus kippt die Annahme ab der Zuweisung (`TC022` danach); in einer Schleife meldet die Typprüfung nichts, die Laufzeit wirft
beim Eintritt in das `defined`-Ziel.

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"Rein theoretisch ist das verhalten der schleife im laxen modus ok, aber im strikten nicht.
Ich hätte folgendes erwartet, und das dann auch für beide modi umgesetzt:

Wird var x jemals = undefined gesetzt oder auf einen wert, von dem wir nicht sicher wissen, dass er defined ist, wird es automatisch undefined
typisiert, nicht defined. Das heißt, dass ab dem var statement klar ist, ob x defined oder undefined werte enthalten kann. Da soll nichts
kippen."**

Stand: noch nicht gebaut; wird zusammen mit DEFINED_LITERALS eingereiht.

**Nachfragen:** (1) Dieselbe Regel für `var a = [1, 2]`: wird im Gültigkeitsbereich `a[i] = undefined` (oder ein nicht sicher definierter
Wert) geschrieben, ist `a` ab dem `var` ein normales `int[]`, sonst ein defined-Array? (2) Ein defined-Array bei der Übergabe an einen
`int[]`-Parameter teilen (sonst sortiert `Sort(int p[])` nur eine Kopie) oder auch dort kopieren?

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"1: Ja definitiv.
2: Gibt es kein p.Sort()? Ich habe mit der überhabe bauchschmerzen"**

**Vorschlag zu Punkt 2:** (1) Regel: ein defined-Array wird in einen `int[]`-Parameter immer kopiert, wie in eine `int[]`-Variable. (2) Die
Kopie entfällt, wo bewiesen ist, dass die Methode nie in das Array schreibt und es nicht weitergibt. (3) Wo die Methode schreibt, warnt der
Aufruf. (4) Verändernde Methoden gehören auf den Empfänger (`class extends T[]`) oder deklarieren `defined int p[]`.

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"Punkt 1-3 finde ich so gut. Können wir die linq-funktionen so wie in c# bauen? Sodass sort
nicht das original verändert, sondern ein ISortedEnumerable<T> zurückgibt?"**

Stand: Punkt 1-3 entschieden, nicht gebaut. Zur linq-Frage gemessen: `OrderBy`/`OrderByDescending`/`Reverse` gibt es im linq-Paket auf
Arrays und Listen schon, sie verändern das Original nicht und liefern ein `Query<T>`; es fehlen ein eigener sortierter Typ, `ThenBy` und
die verzögerte Ausführung.

**Umgesetzt (Defined-Literale, `var`-Regel, Kopierregeln)** (23.12.2026, [DEFINED_LITERALS](spec/DEFINED_LITERALS.md) Abschnitt 7 "As built",
SPEC 8.4.2; Fälle native/5679, 5680, types/3231 bis 3234):

- **Literale** (Punkte 1 bis 3): das Literal eines `var` wird nach seinen Werten typisiert und ist ein defined-Array, wenn jedes Element sicher
  definiert ist - für alle Elementtypen (Zahlen, `bool`, `char`, `string`, Enums, Klassen). Hat das Literal ein typisiertes Ziel, entscheidet das
  Ziel (`int b[] = [1, 2]` bleibt ein normales Array). `var x = [1, 2]; int y[] = x` kopiert und warnt (`TC058`).
- **`var` wird einmal typisiert** (Arrays und einzelne Werte, beide Modi): wird im Gültigkeitsbereich irgendwo `undefined` oder ein nicht sicher
  definierter Wert zugewiesen (`x = undefined`, `a[i] = v`, `a = anderes`, `&x`, ein `ref`-Argument), gilt das ab dem `var`-Statement: `TC022` an
  jeder Verwendung, die einen definierten Wert braucht, auch an denen davor und in Schleifen; das Array ist dann von Anfang an ein normales.
- **Punkt 4:** nichts wird mehr an Ort und Stelle umgewandelt, was jemand hält. Ein defined-Array in eine Deklaration ohne `defined` (Variable,
  Feld, statisches Feld, Rückgabetyp) wird stillschweigend kopiert; ein normales Array in eine `defined`-Deklaration ist ein Fehler (`TC057`, hinter
  `any` die `ArgumentException`), `copy b` ist der Weg. Ein Array, das niemand hält (Literal, `new int[n]`, Ergebnis eines Aufrufs, frisches
  Argument, ein Array des zurückkehrenden Aufrufs), ändert sich ohne Kopie.
- **Parameter** (Vorschlag Punkte 1 bis 3): ein defined-Array wird in einen `int[]`-Parameter kopiert; die Kopie entfällt, wo die Methode
  nachweislich nur liest (Elementzugriffe, `Length`/`Count`/`length`, `foreach`); wo die Methode in den Parameter schreibt, warnt der Aufruf
  (`TC059`).
- **Zusatz (Literal passt nicht zum Ziel):** `int a[] = ['a']`, `int bad[] = [1, "z"]`, `Dog d[] = [new Dog(), "rex"]` sind jetzt Fehler der
  Typprüfung (`TC001`/`TC002`/`TC003`), wie `string s[] = [true]`.
- **Neu dazu, weil sonst nicht benutzbar:** `defined int[]` als Rückgabetyp einer Methode oder Typ einer Property (`defined float[] Normal()`).
  Ohne ihn kann keine Methode ein defined-Array an einen Aufrufer geben, den die Typprüfung verfolgen kann.

Abweichungen und offene Fragen an den Besitzer:

1. **Literal hinter `any`** (`any x = [1, 2]`): DEFINED_LITERALS Abschnitt 3 nennt `any` neben `var`. Gebaut ist nur `var`; hinter `any` bleibt das
   Literal das Array ohne Elementtyp. Mit Typisierung nach Werten änderten 19 bestehende Fälle ihre Ausgabe: ein solches Array wandelt sich nicht
   mehr in eine `byte[]`- oder `int[16][]`-Deklaration, wählt die Überladung `int[]` statt `any[]` (ARRAY_OVERLOADS Abschnitt 7 und die Fälle 5661,
   5663, 5674 sagen das Gegenteil), und JSON schreibt `3.0` für die `3` in `[0.1, 3]`. Es ist eine Bedingung im Compiler (`FcLitArray.ofVar`).
2. **`var` mit unbekanntem Startwert** (`var n = buffer.length`, Ergebnis einer nativen Funktion, ein Wert aus `any`): bleibt so unbekannt wie
   bisher, ohne Meldung. Wörtlich nach der Regel ("von dem wir nicht sicher wissen, dass er defined ist") wären das 306 neue `TC022` im Repository,
   fast alle für Werte, die nie `undefined` sind. Deklarierte Variablen (`int n = 0`) behalten die bisherige Regel.
3. **Migration:** die spark-Erweiterungen `blocks` und `mesh` gaben an 35 Stellen normale Arrays an `defined float[]`-Parameter (bisher an Ort und
   Stelle umgewandelt); ihre Vektor-Hilfsmethoden liefern jetzt `defined float[]`. 14 neue `TC022`-Warnungen durch die `var`-Regel (Pakete `ui`,
   `usb`, spark `services`, `ext/markdown`, `ext/markup`).

Grenzen: Arrays ab Rang 2 und `T a[]` eines Typparameters behalten die alte Regel (innere Arrays werden an Ort und Stelle defined);
`copy!defined int[] b` ergibt weiterhin kein defined-Array.

**Antwort des Besitzers zu den drei Punkten, 23.12.2026** (wörtlich): **"1: genau so hätte ich es auch erwartet, das geht so.
2: was heißt bisherige Regel in dem Fall genau?
3: wenn sich die Warnungen lösen lassen, mach das bitte"**

Stand: (1) bleibt wie gebaut. (3) die 14 Warnungen sind behoben (23.12.2026). (2) beantwortet, Entscheidung offen. Gemessen: ein Startwert, der
als "kann undefined sein" deklariert ist (Feld `int length`, Methode `int F()`), macht das `var` schon heute zu "kann undefined sein" (`TC022`).
Ist der Typ des Startwerts unbekannt (`any`), ist das `var` ein `any` und wird gemeldet (`TC019`, strikt ein Fehler). Still bleibt das Element
eines normalen Arrays (`var n = x[0]` mit `int x[]`, ebenso `int n = x[0]`): in ein `defined int` ohne Meldung, die Laufzeit wirft bei
`undefined`.

**Nachfrage:** Soll ein Element eines normalen Arrays (`var n = x[0]`) als "kann undefined sein" gelten und warnen? (Empfehlung war: still lassen.)

**Antwort des Besitzers, 23.12.2026** (wörtlich): **"Undefined an defined sollte werfen, wenn ich mich nicht irre. Also sollten wir zumindest
warnen, wenn nicht sogar einen Fehler melden"**

**Umgesetzt (23.12.2026):** ein Element eines normalen Arrays (`x[0]`, die Variable eines `foreach` darüber) gilt als "kann undefined sein", wie ein
Feld `int length` oder eine Methode `int F()`: `TC022`, wo ein definierter Wert gebraucht wird, lax eine Warnung, strikt ein Fehler - direkt gelesen,
durch ein `var` oder durch eine deklarierte normale Variable (`int f = x[1]`). Für Zahlen, `bool`, `char` und Enums; für Strings und Objekte wird
nichts gemeldet, wie bei Feldern. Elemente eines `defined T[]`, eines `var`-Literals, das defined bleibt, und von Byte- und Word-Puffern bleiben
definiert. Wege hinaus: `defined int x[]`, `x[0] ?? 0`, nach einer Prüfung `trust x[0]`. Eine Prüfung allein (`if (n != undefined)`) genügt der
Typprüfung nicht, das war auch bei Feldern so.

- **Gemessen:** 136 neue `TC022` in den 233 Projekten des Repositorys, alle in laxen Projekten, in strikten keine. Alle behoben: Felder, lokale
  Arrays und Rückgabetypen, deren Elemente immer gesetzt sind, sind jetzt `defined` (`ui`, `ui.code`, `ui.docking`, `windows`, `circuits`,
  `circuits.ui`, `assistant`, spark `services`, `blocks`, `mesh`, `pixel`, das Beispiel AudioFuzz). In Paketen liefern damit `Window.Size()`,
  `Position()`, `WorkArea()`, `PointerWorkArea()`, `Circuits.Symbols.AxisEnd` und die Messmethoden von `Circuits.Scope` ein `defined int[]` bzw.
  `defined float[]`. In `SetRegions` (`ui.code`) steht eine Prüfung mit `trust`.
- **Nicht gebaut, Frage an den Besitzer:** Elemente einer `List<int>` und Werte eines `Dictionary<string, int>` (`l[0]`, `d["a"]`, `foreach`) sind
  weiter still, obwohl sie `undefined` halten können und die Laufzeit dann genauso wirft. Dieselbe Regel dort gäbe 346 weitere Warnungen.

**Nachfrage:** linq um `IOrderedEnumerable<T>`, `ThenBy`/`ThenByDescending`, `Order()`/`OrderDescending()` und verzögertes Sortieren wie in C#
erweitern?

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"Dann brauchen wir Sort ja garnicht. die erweiterung fände ich allerdings gut. Das einzelne
Order ist auch okay, ich habe da allerdings eine frage: OrderBy(i => i) würde funktionieren, oder?"**

Stand: nicht gebaut, eingereiht nach dem laufenden Umbau der Array-Typen. Kein veränderndes `Sort` für Arrays. Gemessen: `a.OrderBy(i => i)`
funktioniert heute schon (Array und Liste, das Original bleibt unverändert).

**Umgesetzt** (22.12.2026, nur das Paket `linq`, kein Eingriff in Compiler oder Laufzeit): `OrderBy`/`OrderByDescending` und neu `Order()`/
`OrderDescending()` (nach dem Element selbst) liefern auf `Query<T>`, `List<T>` und `T[]` ein `OrderedQuery<T>`: eine Unterklasse von `Query<T>`
(alle Operatoren bleiben, `Query<T> q = a.OrderBy(k)` gilt weiter), die die Schnittstelle `IOrderedEnumerable<out T> : IEnumerable<T>` erfüllt.
Nur dieser Typ hat `ThenBy(key)`/`ThenByDescending(key)`: beliebig viele weitere Schlüssel, jeder mit eigener Richtung; `ThenBy` liefert eine neue
sortierte Abfrage, die vorherige bleibt, wie sie war. Die Sortierung ist stabil (Merge-Sort über alle Schlüssel, `Linq.SortBy`) und verzögert:
`OrderBy`/`ThenBy` merken sich nur die Schlüssel, sortiert wird beim Aufzählen, jede Aufzählung liest die Quelle neu, jeder Schlüssel läuft einmal
je Element und Aufzählung. Das Original wird nie verändert, ein veränderndes `Sort` für Arrays gibt es nicht. `a.OrderBy(i => i)` gilt weiter.
Geändert für bestehenden Code: weil nicht mehr beim Aufruf sortiert wird, muss die Quelle beim Aufzählen noch leben, wie bei `Where`/`Select`
schon immer (`var s = [3, 1, 2].OrderBy(i => i)` hält eine Abfrage über ein Array, das mit der Anweisung gestorben ist; in derselben Anweisung
aufgezählt - `.ToList()`, `.First()` - gilt es weiter). Eine Variable vom Typ der Schnittstelle erreicht nur `ThenBy`/`ThenByDescending` und
`foreach` (die Operatoren sind Methoden von `Query<T>`, keine Erweiterungen der Schnittstelle).
([Arrays und Listen](language/07-arrays-and-lists.md#ordering); Fälle native 5656, vm-lq 0190, die Tests des Pakets `packages/linq/testing`)

**Frage des Besitzers, 22.12.2026** (wörtlich, zur gestorbenen Quelle von `var s = [3, 1, 2].OrderBy(i => i)`): **"Liegt der besitz des arrays
dann in dem lokalen scope des orderby, oder wo ist der, wenn er temporär ist? ansonsten sollten wir uns eine möglichkeit schaffen, herauszufinden
ob ein wert statement-temporär ist, um es "in sicherheit zu bringen". So könnte OrderBy den Besitz an das Query heften. (zb "if (this is
temporary)" oder "if (value is temporary)")"**

Antwort und **umgesetzt** (22.12.2026, nur das Paket `linq`, kein Eingriff in Compiler oder Laufzeit): Den Test gibt es schon - `try
x.TakeTo(obj)` verschiebt `x` nur, wenn es dem laufenden Aufruf gehört (ein frisches Argument, ein Lokal), und gibt `true`/`false` (SPEC 2.2);
`Linq.From` und `Concat`/`Zip` nehmen so ein frisches Argument. Gemessen: der frische **Empfänger** eines Aufrufs (`[3, 1, 2].OrderBy(k)`,
`Make().Where(p)`) gehört nicht dem Aufruf, sondern den Anweisungs-Temporären des Aufrufers (SPEC 2.1) - dort gibt `try this.TakeTo(q)`
`false`, in einer Methode wie in einer Erweiterung. Für ihn gilt die andere bestehende Regel: ein Temporäres, auf das ein Objekt in einem
**Feld** zeigt, geht mit dem Objekt, wenn dieses beansprucht oder zurückgegeben wird. `Query<T>` hält deshalb in zwei Feldern (`from`, `second`),
woraus es liest - die Sammlung oder die Abfrage, auf der der Operator aufgerufen wurde, und die zweite Folge von `Concat`/`Zip` (vorher nur im
Lambda der Abfrage gebunden, das nichts mitnimmt). Eine Regel für alle verzögerten Operatoren: **eine Abfrage besitzt, was ihr als Temporäres
übergeben wurde, an jedem Glied einer Kette** - `[3, 1, 2].OrderBy(k)`, `Make().Where(p).OrderBy(k).ThenBy(k2)`, `[..].Where(p).Take(2)`,
`Linq.From([..]).OrderBy(k)`, `a.Concat(Make())` in einer Variable gehalten und später aufgezählt; alles stirbt mit der Abfrage (`delete q`, Ende
des Scopes). Was dem Aufrufer gehört (Variable, Feld), wird nie genommen: die Felder verweisen nur. `ThenBy` auf einer in einer Variable
gehaltenen Abfrage lässt diese, wo sie ist; auf einer temporären behält es sie. Eine Funktion kann eine Abfrage über ihr eigenes Lokal
zurückgeben (`return mine.Where(p)`): das Lokal geht nach der Regel von `return` mit. Kosten, gemessen in der VM: ein Operator-Aufruf kostet
rund 0,7 µs mehr (das Feld und der Gang von `return` darüber), unabhängig von der Größe der Quelle. Ein eigenes `is temporary` ist nicht gebaut.
(Fall native 5670, VM und nativ, nativ auch mit AddressSanitizer/LeakSanitizer; die Tests des Pakets)

**Frage:** In den Blöcken `class extends List<T>` und `class extends T[]` von linq fehlt bei `Select`, `Join`, `ToList`, `ToArray`, `Concat`,
`Zip`, `ForEach` und `SelectMany` das `public` (direkt auf einem Array oder einer Liste aufgerufen sind sie "private", `TC012`); ergänzen?

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"Public ergänzen"**

**Umgesetzt** (22.12.2026, nur das Paket `linq`): jede Weiterleitung der beiden Blöcke, die einen öffentlichen Operator von `Query<T>`
spiegelt, ist `public` - neu 18: auf `List<T>` `Select`, `SelectProperty`, `SelectMember`, `SelectMany`, `Concat`, `Zip`, `ToArray`,
`ForEach`, `Join`, `ToList`, auf `T[]` `Select`, `SelectMany`, `Concat`, `Zip`, `ToArray`, `ForEach`, `Join`, `ToList`. Beide Blöcke haben
damit keine nicht-öffentliche Methode mehr; `nums.Select(f).Join(",")` geht direkt auf Array und Liste. Nicht angefasst: `Linq.Repeat` (in
den Dokumenten genannt, im Paket ohne `public`) - nicht Teil der Frage. (Tests des Pakets: jede Methode direkt auf einem Array und auf einer
Liste; Fall native 5670)

**Nachfrage zu Punkt 3** (Beispiel: `any x = S.Lit()` mit `any Lit() { return [1, 2, 3]; }`, dann `S.F(x)` bei `F(int a[])` neben
`F(string a[])`): (A) die Laufzeit prüft die Elemente und wählt danach, oder (B) ein Array ohne Elementtyp passt nur auf eine
`any[]`-Überladung, sonst wirft der Aufruf und verlangt `S.F(x!int[])`?

**Antwort des Besitzers, 22.12.2026** (wörtlich): **"Cast verlangen"**

### Nachtrag 21.12.2026 (7): Typargumente bei `new`, `is generic`, Ergebnis eines `undefined lambda`

**Fragen** (aus der Messung zu Punkt 5 von Nachtrag (6): 326 deklarierte Typen ohne Typargument, 348 `new X()` ohne, 6 mit voll typisiertem
Ziel, 53 `is of List`/`!List`/statischer Zugriff, 19 rohe Basisklassen): (1) Darf `List<int> x = new List()` das Typargument vom Ziel nehmen, oder
muss es `new List<int>()` heißen? (2) `is of List` und `x!List` ohne Typargument: Vorschlag, die rohe Form nur dort zu erlauben, als "irgendeine
List". (3) `undefined lambda f = () => 5`: ein Lambda, das einen Wert liefert, bei `undefined lambda` erlauben und den Wert verwerfen?

**Antwort des Besitzers, 21.12.2026** (wörtlich): **"1: Das sollte allgemein zur Pflicht werden.
2: Wie wäre zusätzlich "x is generic List"? Das würde uns die unterscheidung zwischen nicht generischem typ und irgendeinem generischen ermöglichen
3: Ja, wie bei aufrufen in methoden."**

**Nachfrage** zu `is generic List`: (a) Soll `generic List` auch als deklarierter Typ (Parameter, Feld, Variable) und im Cast (`x!generic List`)
erlaubt sein, oder nur bei `is`? (b) Vorschlag für einen Wert vom Typ `generic List` (auch die Variable aus `if (x is generic List l)`): Lesen
liefert `any` (`l[0]`, `foreach`), Schreiben (`l.Add(v)`) wird zur Laufzeit gegen das echte Typargument geprüft - wie die rohe Form heute. Überall
erlauben mit dem Verhalten aus (b), oder nur bei `is`?

**Antwort des Besitzers, 21.12.2026** (wörtlich): **"Überall erlauben"**

**Umgesetzt** (22.12.2026): (1) Eine generische Klasse oder Schnittstelle ohne Typargumente ist der Fehler `TC045`, in Lax und Strict: im
deklarierten Typ (Variable, Feld, Parameter, Rückgabe, Lambda-Typ, Typargument), bei `new X()`, in der Basisliste, im Cast und bei `is of X`. Die
Meldung nennt die Form (`new List<int>()`, `generic List`, `is generic List`). Frei bleiben der statische Zugriff (`List.Of(...)`) und eine nicht
generische Klasse gleichen Namens neben der generischen. `class extends List` heißt `class extends List<T>` (die Namen gehören der Erweiterung, die
Anzahl muss stimmen). (2) `generic X` ist ein Typ überall, wo ein Typ steht, dazu `x is generic X [name]` und `x!generic X`: jedes `X<…>` passt ohne
Cast hinein, heraus in ein `X<int>` nur mit Cast (wie aus `any`: Lax Warnung, Strict Fehler); Lesen liefert `any`, Schreiben prüft die Laufzeit
gegen das echte Typargument. `generic` ist nur vor einem Klassennamen ein Wort; `generic Dog` einer nicht generischen Klasse ist `TC046`,
`new generic List()` ein Fehler. (3) Ein Lambda, das einen Wert liefert, passt in ein `undefined lambda<…>`; der Aufruf liefert nichts (`TC019`,
wenn das Ergebnis benutzt wird). Dazu: der Hinweis von `TC001`/`TC002` für ein Lambda aus `any` nennt `raw!lambda`. Das ganze Repo ist umgestellt
(Prelude, Pakete, spark, Beispiele, Vorlagen, Testfälle, Doku, der Markup-Generator): echtes Typargument, wo es klar war, `generic X`, wo irgendeine
Instanz gemeint ist, `X<any>` für gemischte Werte. Editor: `UI.Code.FireLexer` färbt `generic` vor einem Klassennamen, die Vervollständigung bietet
es an. Offen geblieben: `new X[n]`, `x!X[]` und `is of X[]` einer generischen Klasse verlangen keine Typargumente; ein Lambda-Typ kann als
Rückgabetyp nur `generic X` nennen (`List<int> lambda<int>` kennt der Parser nicht). ([SPEC](spec/SPEC.md) 5.5, 5.8, [TYPES](spec/TYPES.md),
[TYPING](spec/TYPING.md); Fälle types 3200-3207, native 5647-5649.)

### Nachtrag 21.12.2026 (6): Rückgabetyp im Lambda-Cast, Lücken der Lambda-Prüfung, Typargumente sind Pflicht

**Fragen** (aus der Umsetzung von Nachtrag (5)): (1) Wie schreibt man einen Rückgabetyp im Lambda-Cast (`x!lambda<int>` nennt nur Parameter)?
(2) `x!lambda` prüft die Anzahl der Parameter nicht, wenn das Ziel keine hat. (3) Ein Argument eines generischen Parameters `T`, das an einen
Lambda-Typ gebunden ist (`list.Add(raw)`), wird zur Laufzeit nicht geprüft. (4) Speichern über einen Empfänger vom Typ `any` (`anyObj.h = raw`)
lässt sich nicht vorab prüfen. (5) `Box` ohne Typargumente gilt als `Box<any>`. (6) Ist das Typargument einer generischen Methode zur Laufzeit
unbekannt, werden ihre `lambda<T>`-Parameter nicht geprüft. (7) `any` über `: base(text, onClick)` bekam kein `TC002`.

**Antwort des Besitzers, 21.12.2026** (wörtlich): **"1: x!(int lambda<string>) passt.
2: wie wird ein lambda ohne rückgabetyp deklariert? nur "lambda" oder "undefined lambda"? Würden wir auf letzteres setzen, könnten wir die kurze
form "lambda" in casts für implizite herleitung nutzen
3 und 6 sollten geschlossen werden. 7 genauso.
4: Fraglich ist, ob wir einen cast vorab erzwingen sollten, aber vorerst ist das so ok.
5: Wenn Box ein Typargument braucht, sollte das auch zwingend spezifiziert werden müssen. Bei allen Objekten."**

**Nachfrage 2**: Heute gibt es beide Formen: `lambda<int> f` (Rückgabetyp weggelassen, gilt als `any`; 669 Stellen im Repo) und `undefined lambda<int> f`
(gibt ausdrücklich nichts zurück). Soll der Rückgabetyp in Deklarationen Pflicht werden, damit `x!lambda` im Cast die Signatur aus dem Ziel herleitet?

**Antwort des Besitzers, 21.12.2026** (wörtlich): **"Pflicht machen"**

**Nachfrage**: Soll `x!lambda<int>` im Cast (Parameter ohne Rückgabetyp) den Rückgabetyp ebenso aus dem Ziel herleiten wie der nackte Cast `x!lambda`?

**Antwort des Besitzers, 21.12.2026** (wörtlich): **"Den offenen Punkt würde ich aus dem Bauchgefühl heraus genauso umsetzen"**

**Umgesetzt (21.12.2026):** (1) Der Cast nennt den Rückgabetyp in Klammern: `x!(int lambda<string>)` hat diesen ganzen Typ und prüft zur
Laufzeit Anzahl und Typen der Parameter, das Ergebnis bei jedem Aufruf; der Test ist `x is of (int lambda<string>) l`. `x!lambda` nimmt den ganzen
Typ aus der Lambda-Deklaration, in die der Wert geht (`int lambda<int> d = raw!lambda` prüft wie `int lambda<int>`, auch an einem Argument), `x!lambda<int>`
dort den Rückgabetyp; ohne eine solche Deklaration (`var`, `any`, ein `any`-Parameter, ein Operand) ist beides `TC055`, ein Fehler auch in Lax.
**Rückgabetyp ist Pflicht:** ein Lambda-Typ in einer Deklaration (Variable, Feld, Property, Parameter, Rückgabetyp, Typargument, Parametertyp eines
anderen Lambda-Typs) ohne Rückgabetyp ist `TC054`, ein Fehler in Lax und Strict; ausgenommen der Cast und der Test selbst (`x!lambda<int>`,
`x is of lambda<int> l`), Selektoren (`lambda member<T>`) und Ausdrucksbäume (`lambda expression<T>`). Das Repo ist umgestellt (570 Stellen in
`.fire`-Quellen: tools/spark 232, tests/cases 142, packages 188 - ui 65, windows 31, linq 17, http 14, ui.docking 13, ui.code 11, filesystem 7, data 7,
http.pages 5, process 4, testing 3, i18n 3, circuits.ui 3, ui.host 2, wifi 1, markdown 1, gpio 1 -, Prelude 4, tests/ide 3, tests/linkage 1 und 4 in
ihren `.script`-Dateien; Doku 28 Stellen und das Beispiel in SPEC 4.3): `undefined` für Handler, die nichts geben (`On...`, `...callback`, `action`,
`done`, `reply`, ...), `bool` für Prädikate, sonst `any`. Der Markup-Generator nimmt `undefined lambda OnClick` als Ereignis ohne Rückgabe
(`markupderive.c`). (3) Ein Argument an einen Parameter, dessen Typ einen Typparameter nennt, der an einen Lambda-Typ gebunden ist
(`List<undefined lambda<string>>.Add(raw)`, `T item` eines `Holder<int lambda<int>>`), braucht aus `any` einen Cast (`TC002`) und wird beim Aufruf
geprüft wie eine Deklaration. (6) Das Typargument einer generischen Methode, das der Typprüfer aus den anderen Argumenten herleitet, geht in die Prüfung
an der Aufrufstelle ein (gegen den eingesetzten Parametertyp; aus einem `any`-Wert ist `T` `any`, das Lambda muss dann jeden Wert nehmen); ein Aufruf
über einen Empfänger vom Typ `any` kennt kein Typargument und bleibt ungeprüft (wie Punkt 4: vorerst so). (7) Die Argumente von `: base(...)` werden
geprüft wie die jedes Aufrufs (`TC002` aus `any`, die Wahl des Konstruktors nach Überladung, die Lambda-Prüfung zur Laufzeit); dieselbe Lücke hatte
`base.M(...)` (der Empfänger `base` galt als `any`: weder Argumente noch Ergebnis waren typisiert) - jetzt ist er die Basisklasse mit ihren
Typargumenten, ein bekannter Typfehler dort ist ein Fehler auch in Lax; `this(...)` gibt es in Fire nicht. Wo der Typprüfer bewiesen hat, dass der Wert passt, wird nichts geprüft. ([SPEC](spec/SPEC.md)
4.3 und 5.1, [TYPING](spec/TYPING.md) Phase 4, [errors](tools/errors.md) `TC054`/`TC055`; Fälle types 3196-3199, native 5645-5646.)

### Nachtrag 21.12.2026 (5): Lambda-Zuweisung ohne Prüfung, `OnError` typisiert, Arrays und `lambda<any>`

**Frage 2** (aus der Umsetzung von Nachtrag (4)): Zur Laufzeit prüfen nur Deklarationen, Parameter und Feld-Initialwerte die Signatur eines Lambdas
aus `any`. Eine einfache Zuweisung (`f = raw`) an eine vorhandene Variable oder ein Feld prüft weder Anzahl noch Typen der Parameter (auch für den
alten Fall `lambda<Animal>`/`Dog`). Schließen?

**Antwort des Besitzers, 21.12.2026** (wörtlich): **"Ja definitiv sollten wir das schließen. Da wo es bewiesen ist, sparen wir uns natürlich die
prüfungen."**

**Frage 3a**: Die Linq-Erweiterung für Arrays (`class extends array`) deklariert `lambda<any>`, also ist `int[] a; a.Where((int x) => ...)` jetzt ein
Fehler (ebenso `Sort((string a, string b) => ...)` auf einem rohen `List`). Sollen Arrays typisierte Überladungen bekommen?

**Antwort des Besitzers, 21.12.2026** (wörtlich): **"Die einzige saubere Variante die mir einfällt wäre, alle Arrays generisch zu machen"**

**Frage 3b**: `Http.Server.OnError` und `Http.Pages.OnError` sind `lambda<any>`; Aufrufer schreiben `(any e)`. Zu `lambda<Exception>` /
`lambda<Http.PageError>` ändern?

**Antwort des Besitzers, 21.12.2026** (wörtlich): **"Ja, bitte."**

**Frage 1** (Beispiel): `class Box<T> { public any lambda<T> f; construct(any lambda<T> g) { this.f = g } }`, `any raw = (int x) => x * 2`,
`new Box<any>(raw)` geht durch, erst `b.f("a")` wirft im Lambda; `any lambda<any> g = raw` wirft sofort. Auch `new Box<string>(raw)` geht durch, in Lax
und Strict ohne Meldung. Soll ein Lambda-Typ mit Typparameter (`lambda<T>` mit `T` = `any`) ebenso streng sein?

**Antwort des Besitzers, 21.12.2026** (wörtlich): **"Wenn wir das gleiche verhalten wie bei objekten annehmen, müsste die zeile mit dem konstruktor
vor allem schon werfen, weil "any" nicht zu any lambda<T> gecastet wurde. Der nächste Punkt ist wie du erkennst, dass int nicht zu any passt. Das
müsste auch schon bei der übergabe an den konstruktor werfen. Das sollte auf jeden Fall strenger werden."**

**Nachfrage 3a**: Arrays haben ihren Elementtyp schon (`int[]`); es fehlt eine Erweiterung, die ihn sieht: `class extends T[]`, deren Methoden
`lambda<T>` nehmen, statt `class extends array` mit `lambda<any>`. So gemeint?

**Antwort des Besitzers, 21.12.2026** (wörtlich): **"Die Erweiterung, wie du sie beschreibst, wäre schön."**

Vorschlag dazu: [ARRAY_EXTENSIONS](spec/ARRAY_EXTENSIONS.md) (21.12.2026; gebaut am 22.12.2026, siehe unten).

**Fragen** (ARRAY_EXTENSIONS Abschnitt 7): (1) `class extends array` behalten (als `any[]`) oder Fehler? (2) Konkrete Elementtypen (`class extends
int[]`)? (3) Gilt `class extends T[]` auch für Puffer (`T` = `byte`/`word`)? (4) Constraints an Methoden der Erweiterung (`T Sum() where T is of
float`) später, zusammen mit "Constraints nach Namen"? (5) Reihenfolge mit Punkt 5 von Nachtrag (6) (Typargumente sind Pflicht)?

**Antwort des Besitzers, 21.12.2026** (wörtlich): **"1: Sollte ein Fehler werden
2: Vorerst können wir uns das sparen
3: Ja, bitte
4: Das ist ein plan. die reihen wir zusammen ein.
punkt 5 würde ich dann auch zusammen damit bauen"**

**Umgesetzt** (22.12.2026): `class extends T[]` erweitert jedes Array und jeden Puffer; `T` ist der Elementtyp des Arrays, auf dem die Methode läuft
(Puffer: `byte`, zur Laufzeit `int`, bzw. `word`). `class extends array` ist ein Fehler, der die neue Form nennt, `class extends int[]` (und
`class extends Dog[]` eines Typs derselben Datei) ebenso; Constraints an den Methoden gibt es noch nicht. Der Typprüfer bindet `T` beim Aufruf an den
Elementtyp, zur Laufzeit kommt `T` aus dem Elementtyp, den das Array trägt (VM und nativ gleich); ein Aufruf auf einem Array mit statisch bekanntem
Elementtyp typisiert den Empfänger vorher wie ein Parameter `int a[]`, damit auch ein noch untypisiertes Literal (`var a = [1, 2]`) dasselbe `T`
bindet. linq nutzt die Form (`Where(bool lambda<T> pred)`, `Query<T>`, `T First()`); `nums.Where((int n) => ...)` geht wieder. **Anders als im
Vorschlag:** Für ein Array von Arrays oder von Lambdas (`int[][]`) trägt die Laufzeit keinen Elementtyp, dort ist `T` auch für den Typprüfer `any`
(Abschnitt 3 wollte `int[]`); über `any` auf einem Array ohne Elementtyp wird ein `lambda<T>` beim Aufruf nicht geprüft (Abschnitt 4 wollte die
`ArgumentException`). **Nicht gebaut:** Abschnitt 5, die Überladungsauswahl nach dem Elementtyp (`F(int[])` neben `F(string[])` bleibt eine doppelte
Definition; seither gebaut: [ARRAY_OVERLOADS](spec/ARRAY_OVERLOADS.md), Nachtrag 22.12.2026 "Umgesetzt (Punkt 1)"). ([ARRAY_EXTENSIONS](spec/ARRAY_EXTENSIONS.md) "As built", [SPEC](spec/SPEC.md) 5.5.1; Fälle types 3208-3212, native 5650-5651.)

**Umgesetzt** (21.12.2026; Fragen 1, 2 und 3b - 3a ist offen): (2) Jede Stelle, an der ein Lambda in eine Lambda-Deklaration geht, prüft Anzahl und
Typen seiner Parameter wie eine Deklaration (`CheckLambdaSignature`, `CheckLambdaTypes`): auch die Zuweisung an eine vorhandene Variable, ein Feld (auch
über `this` und ein anderes Objekt), eine Property, ein statisches Feld, ein Element eines Arrays oder einer `List`, ein `with` und ein `return` - VM und
nativ, auch der alte Fall `lambda<Animal>`/`Dog`. Wo der Typprüfer bewiesen hat, dass der Wert passt (ein Lambda-Literal, ein Wert eines passenden
Lambda-Typs, `undefined`), wird nichts geprüft, jetzt auch bei Deklarationen und Feld-Initialwerten (`lambdaStores`/`provenLambdas`). (1) Ein Lambda aus
`any` verhält sich wie ein Objekt aus `any`: in eine Lambda-Deklaration (Variable, Parameter auch `lambda<T>`, Feld, Zuweisung, Rückgabe) nur mit Cast -
`TC001`/`TC002`/`TC003`, in Lax eine Warnung, in Strict ein Fehler, mit dem Hinweis `raw!lambda<int>`. `x!lambda<int, Dog>` und `x is of lambda<int> l`
behalten die Parametertypen und prüfen sie zur Laufzeit (der Test ohne Ausnahme); einen Rückgabetyp nennt der Cast nicht (die Syntax hat keine Form
dafür - offen). `lambda<T>` prüft gegen das Typargument von `T` dort, wo der Code läuft (Objekt, Basisklasse, Aufruf): `new Box<string>(raw)` mit einem
`(int x)`-Lambda wirft schon im Konstruktor, `Box<any>` (und die Rohform) wie `lambda<any>`; ein Lambda mit einem Typparameter der eigenen Klasse
(`(T x) => x`) geht weiter. (3b) `Http.Server.OnError` nimmt `lambda<Exception>`, `Http.Pages.OnError` `lambda<Http.PageError>`; die Aufrufer und
`networking/http.md` schreiben den Typ. Angepasst: `ui`/`ui.docking` (`lambda onClick` an `MenuItem`, `AddButton`, `AddItem`, `AddSplitButton`, `Texts.Row` und den Konstruktoren), spark `Workbench` (`!lambda`) und die `Row` von `TextEditor` und `markup` (`lambda action`); `build --check` aller Projekte
zeigt sonst keinen neuen Fall. ([SPEC](spec/SPEC.md) 5.1, [TYPING](spec/TYPING.md) Phase 4; Fälle types 3194-3195, native 5642-5644.)

### Nachtrag 21.12.2026 (4): Einheiten-Casts über Dimensionen (R5), typisierte Lambdas in `lambda<any>`

**Frage 1** (R5, TYPING Phase 4): `x:cm` und der Cast `x!int:cm` rechnen einen Wert einer anderen Dimension um (`5kg:cm` ist `5000cm`), auch
für einen Wert aus `any`; eine Deklaration `int x : cm` wirft dagegen die `UnitMismatchException`. Soll der Cast bei einer anderen Dimension werfen?

**Antwort des Besitzers, 21.12.2026** (wörtlich): **"Da habe ich mir nochmal Gedanken zu gemacht. Wir sollten das erlauben, da es ja auch ein cast
ist. Allerdings sollte es eine Warnung geben, wenn die Dimension eine andere ist (und das einfache : genutzt wird)"**

**Frage 2** (R4, TYPING Phase 4): `lambda<any> f = (int x) => ...` geht heute durch (Typprüfer und Laufzeit); erst der Aufruf `f("a")` wirft im
Lambda. Streng nach der Regel (Parameter sind `in`) passt ein Lambda, das nur `int` nimmt, nicht in eine Deklaration, die jeden Wert übergibt.
Lassen oder streng?

**Antwort des Besitzers, 21.12.2026** (wörtlich): **"Das sollten wir streng handhaben."**

**Umgesetzt** (21.12.2026): (1) `:` in eine Einheit einer anderen Dimension bleibt erlaubt und rechnet wie bisher (die Zahl in der Basiseinheit), auch
für einen Wert aus `any`; wo der Typprüfer beide Einheiten kennt, warnt das einfache `:` mit `TC053` (in Lax und Strict) - für `x:cm`, `x!int:cm`,
`x!float:cm`, die Anker-Form `x:` und `x:` zu einer Deklaration; nicht für `::`, einen Wert ohne Einheit und das Ziel `unitless`. R5 ist damit als
"erlaubt" geschlossen. (2) Ein Parameter `any` einer Lambda-Deklaration nimmt nur ein Lambda, dessen Parameter keinen Typ hat, `any` ist oder ein
Typparameter: `lambda<any> f = (int x) => ...` ist ein Fehler (`TC002`, für eine Methode `TC038`, in Lax und Strict) und über `any` zur Laufzeit die
`ArgumentException` (`CheckLambdaTypes`, VM und nativ). Angepasst: `Http.RouteEntry` und die Enumeratoren von `linq` halten ihr Lambda als `any`,
spark `Knowledge.Load` eine `List<string>`. ([TYPING](spec/TYPING.md) 4.4 und Phase 4; Fälle types 3190-3193, native 5640-5641.)

### Nachtrag 21.12.2026 (3): Feature-Stufe 3 (`CheckedElements`), jedes Programm ist Stufe 3

**Frage** (aus TYPING Phase 4): Die neuen prüfenden Befehle `CheckElementWidth` (Schreiben über ein Array unbekannten Typs, Werte eines
Typparameters in eine Breite) und `CheckLambdaTypes` (Parametertypen eines Lambdas aus `any`) stehen auf der neuen Stufe 3. Der Prelude nutzt sie,
also ist jedes übersetzte Programm Stufe 3; eine VM der Stufe 2 lehnt es mit Meldung ab. In Ordnung?

**Antwort des Besitzers, 21.12.2026** (wörtlich): **"Ist ok"**

**Umgesetzt**: so gebaut in Phase 4 (`native/tables/features.def`, [BYTECODE](spec/BYTECODE.md)).

### Nachtrag 21.12.2026 (2): Geprüfte Casts brauchen Feature-Stufe 2, jedes Programm ist Stufe 2

**Frage** (aus TYPING Phase 3): `x!T` prüft jetzt und wirft, wo es vorher still abschnitt. Die prüfenden Befehle (`ConvertWidth` mit Flag 16,
`CoerceType` mit Tag-Bit 0x40) stehen auf der neuen Stufe `CheckedWidths` (2) in `native/tables/features.def`. Weil der Prelude geprüfte Casts
nutzt, ist damit jedes übersetzte Programm Stufe 2; eine ältere VM (etwa auf einem Board) lehnt es mit klarer Meldung ab und muss erneuert werden.
Die Alternative wäre, die prüfenden Befehle auf Stufe 1 zu lassen - dann schneidet eine alte VM still ab.

**Antwort des Besitzers, 21.12.2026** (wörtlich): **"Stufe 2 behalten"**

**Umgesetzt**: so gebaut in Phase 3 (`features.def`, [BYTECODE](spec/BYTECODE.md)); nichts weiter zu ändern.

### Nachtrag 21.12.2026: `Count` für Arrays, Puffer und Strings (`IReadOnlyList<T>`), `is of class` trifft Arrays und Puffer

**Frage** (offene Punkte von Phase 2, TYPING 8): (1) Arrays, Puffer und Strings sind `IEnumerable<T>`, aber nicht `IReadOnlyList<T>`, weil sie kein
`Count` haben (`Length` ist ein eingebautes Mitglied, nicht im Interface). (2) Eine Deklaration `class` nimmt Arrays und Puffer, `is of class` trifft
aber nur Objekte. (3) Ein Cast zwischen Typargumenten, die nie zusammenpassen (`List<int>` nach `List<string>`), ist eine Warnung (TC013) - oder ein Fehler?

**Antwort des Besitzers, 21.12.2026** (wörtlich): **"1: Length ist ein Feld und nicht im Interface, richtig? Dann gebe ihnen Count 2: ja, bitte.
3: Da bin ich mir noch nicht sicher."** Punkt 3 bleibt offen (TC013 bleibt eine Warnung).

**Nachtrag zu Punkt 3** (Frage: TC013 gilt heute für jeden Cast, der nie gelingen kann - fremde Klassen `dog!Car`, eine Klasse und ein Interface,
das keine Klasse verbindet, `"x"!int[]`, Typargumente, die nie zusammenpassen: in Lax eine Warnung, in Strict ein Fehler. So lassen oder immer
ein Fehler?) **Antwort des Besitzers, 21.12.2026** (wörtlich): **"Da es ja schon identisch funktioniert, darf es gerne so bleiben."** TC013 bleibt
für alle diese Casts gleich: Warnung in Lax, Fehler in Strict. Punkt 3 ist damit entschieden.

**Umgesetzt** (21.12.2026): (1) Arrays, Puffer und Strings haben `Count` (derselbe Wert wie `Length`, das bleibt) und sind ein `IReadOnlyList<T>` ihres
Elementtyps - im Typprüfer, in der VM und nativ, auch über `any` (zur Laufzeit geprüft) und mit `is of IReadOnlyList<int>`; der Elementtyp wie bei
`IEnumerable<T>` (genau der Typ, die Breite eines `int` zählt nicht: ein `int[8]`-Array ist ein `IReadOnlyList<int>`). (2) `is of class` ist wahr für
ein Objekt, ein Array und einen Puffer (nicht für einen String, ein Lambda), in VM, nativ und im Debugger gleich; wo der Prelude und `http.rpc` damit
"ein Objekt" meinten, fragen sie die Laufzeit (`__EnvCall(16, x)`, Feature-Stufe Base). ([TYPING](spec/TYPING.md) 3.4 und 8; Fälle types 3141-3142,
native 5583-5584.)

### Nachtrag 20.12.2026: Formatversion und Feature-Stufe in Programmdatei und nativen Modulen

**Frage**: Die Programmdatei hat ein Versionsbyte (1), das nie erhöht wurde; neue Opcodes, Flags (16, 32) und Abschnitte kamen alle unter Version 1
dazu. Eine ältere VM erkennt eine Datei, die sie nicht versteht, nicht sauber (bestenfalls "bytes behind its end", ein neuer Opcode erst beim
Ausführen); native Module (linkage static/shared) und das Programm prüfen sich beim Laden nicht gegenseitig.

**Antwort des Besitzers, 20.12.2026** (wörtlich): **"von mir aus bräuchte man das garnicht, weil neue programme aktuell automatisch auf der neuen vm
laufen. Das könnte in zukunft, wenn die sprache sich verbreiten sollte, natürlich anders aussehen. MMn wäre auf jeden fall eine art abi-version
wichtig."** Auf den Vorschlag (zwei Nummern: Formatversion für den Aufbau der Datei, Feature-Stufe fortlaufend pro Neuerung; forge schreibt die
höchste Stufe, die das Programm wirklich benutzt; die VM lehnt eine höhere Stufe und unbekannte Flag-Bits mit klarer Meldung ab; dieselbe Stufe für
native Module, beim Laden verglichen): **"Ja lass uns das so bauen."**

**Umgesetzt** (20.12.2026): Programmdatei Format 2 mit `level:u16` hinter den Flags, die Stufen in einer Tabelle `native/tables/features.def` (Stufe 1:
alles bisher), forge schreibt die höchste benutzte Stufe, VM und `forge dump` lehnen eine höhere Stufe und unbekannte Flag-Bits beim Laden ab
([BYTECODE.md](spec/BYTECODE.md#formatversion-und-feature-stufe), dort auch, wie man eine Neuerung einträgt). Native Module (`"shared"`: `fire_level_<modul>`,
beim Start geprüft) und Plugins (`FirePlugin.level`, `FIRE_PLUGIN_FORMAT` 8) tragen die Stufe ihrer Runtime; die Schlüssel der Libraries im Cache enthalten
Stufe und Inhalt der Köpfe der Runtime ([NATIVE_BACKEND.md](spec/NATIVE_BACKEND.md#cache-und-schnittstelle)). Tests: smoke 0640-0660.

### Nachtrag 19.12.2026 (3): Typargumente von Interfaces und von Typargumenten zur Laufzeit geprüft, `x!List<int>`

**Frage**: die offenen Punkte des Eintrags darunter (Nachtrag 19.12.2026 (2), "Open (not decided here)") - (1) die Typargumente von Interfaces zur
Laufzeit, (2) Typargumente von Typargumenten (`Json.Deserialize<List<int>>` gab eine rohe Liste, `List<List<int>>` nahm eine), (3) die Rückgabetypen
`List` der Pakete, (4) `Data.Group.Key` ist `any`, (5) der Hinweis von TC001 nennt beim Cast nur die Klasse (`x!List`).

**Entscheidung des Besitzers, 19.12.2026** (wörtlich): **"1: Das sollten wir angehen. 2: Das muss auch noch. 3: Es wäre schön, wenn die typisiert
werden 4: Ich bin mir noch unsicher 5: Ja, setz das bitte um."** Hier umgesetzt: 1, 2 und 5. Punkt 3 (die Pakete typisieren) ist eigene Arbeit, Punkt 4
bleibt offen.

**Was gilt (1: Interfaces).** Ein Objekt hat für ein Interface die Typargumente, die seine Klasse dafür deklariert: `class List<T> : IEnumerable<T>`
gibt einem `List<int>` das `IEnumerable<int>`, eine nicht generische Klasse (`class IntIter : IEnumerator<int>`) feste, `Dictionary<K, V>` ein
`IEnumerable<KeyValuePair<K, V>>`; über Basisklassen und über die Interfaces, die ein Interface erweitert (der erste Weg gilt). Ein rohes Objekt hat `any`.
Passt es nicht, ist es die `ArgumentException` von D10, fangbar, in VM und nativ gleich: "Parameter 'e' is of type IEnumerable<int>, not
IEnumerable<string> (an object of class 'List')." Wo der Typprüfer die Passung bewiesen hat, prüft die Laufzeit nichts (der schnelle Weg bleibt).
Gebaut: der Compiler gibt jeder Klasse die Typargumente ihrer Interfaces in ihren eigenen Typparametern (`interfaceTypeArgs`; in der Programmdatei
`IEnumerable\x05$0`, BYTECODE.md), die VM folgt ihnen in `vmTypeArgFrom`, nativ `ViewToken` und die `targOf_<Klasse>_<k>`-Funktionen (auch für Interfaces).
Nicht geprüft: Arrays, Puffer und Strings als `IEnumerable<T>`.

**Was gilt (2: verschachtelt).** Typargumente werden ganz verglichen, auch das Typargument eines Typarguments: ein `List<List<int>>` nimmt kein
`List<List<any>>` ("... is of type List<List<int>>, not List<List<any>>."), ein `T`, das `List<int>` ist, keine rohe Liste ("Parameter 'value' is of type
T (List<int>), not List<any>."). Regel (VM `vmTextFits`, nativ `targFits`, dieselbe): `any` gewollt nimmt alles, `any` gehabt passt nur zu `any`; gleich
oder davon (kovariant wie bisher), mit den Typargumenten als dieses verglichen, rekursiv. Ein Kopf, der ein Interface ist, dem die Laufzeit nicht folgen
kann: dasselbe Interface vergleicht paarweise, ein anderes lässt durch. Die Texte sind verschachtelt (`List<int>`, `Dictionary<string,List<int>>`,
`any` für ein unbekanntes), nativ ein `TArg` mit `head`, `args`, `objArg`, `asArg`; mit Typparametern zur Laufzeit gebaut (`fireTArgCompose`).
`Json.Deserialize<List<int>>("[1,2]")` ist ein echtes `List<int>`, verschachtelt ebenso; `"[1,\"x\"]"` scheitert mit der `JsonException`, die ein
falsches Element auch in einem Feld gibt ("$[1]: expected 'int', found a string.") - dieselbe Art wie bisher, keine neue. `Json.Serialize` schreibt
den ganzen Typ (`{"$type":"List<int>",...}`, ein inneres `List<int>` ohne eigenes `$type`). `Type.Of<T>()` eines `List<int>` ist weiter die Klasse
`List`. data und reflection legen ihre Objekte über `new List<T>()`/Klassennamen an - dort war nichts zu ändern.

**Was gilt (5: der Cast).** `x!List<int>` (auch `x!IEnumerable<string>`, `x!Dictionary<string, List<int>>`, in generischem Code `x!List<T>`) ist ein Cast
mit Typargumenten: statisch dieser Typ, zur Laufzeit die Klasse und dann die Typargumente wie bei einer Deklaration, sonst "Cannot convert a value of type
'List<any>' to 'List<int>'."; `undefined` bleibt. Der Parser liest die Typargumente nur, wenn sie auf derselben Zeile hinter dem Namen stehen und danach
auf der Zeile kein Name, Literal oder `(` folgt (`a!b < c > (d)` bleibt ein Vergleich); ein Array-Cast nennt die Klasse ohne sie. Der Hinweis von
TC001/TC002 nennt den ganzen Typ: "write 'x!List<int>' where the value certainly is one (or test it: 'if (x is of List l)')" - der Test nennt die
Klasse, `is of List<int>` gibt es nicht.

**Angepasst**: linq (`Query<T>.GetEnumerator` gibt ein `LinqTypedEnumerator<T>` um den rohen Enumerator seiner Operatoren - ein roher ist ein
`IEnumerator<any>`), net.channel (`Net.Channel<T>.GetEnumerator` gibt ein `ChannelIter<T>` über seine Inbox, ein `Channel<any>`), die Fälle 5552-5555 und 5558 (ihr `LooseIter` wird mit dem Typargument gemacht und gibt `any` aus, statt roh durchzugehen),
1640 und 3190 (`$type` von JSON nennt den ganzen Typ). Neu: native 5561-5563, types 3098/3099.

**Offen** (hier nicht entschieden, gebaut ist die vorsichtige Variante): Arrays/Strings als `IEnumerable<T>` bleiben ungeprüft; zwei verschiedene
Interfaces als Köpfe (`IEnumerable<int>` gegen ein Typargument `ICollection<…>`, das die Laufzeit nicht zurückverfolgen kann) lassen durch.

**Antwort des Besitzers, 20.12.2026** (wörtlich, zu den vier offenen Fragen: 1 Arrays/Strings als `IEnumerable<T>`, 2 andere Interfaces als Köpfe,
3 die Leseregel des Casts, 4 `$type` mit dem ganzen Typ): **"1: Das sollte definitiv gemacht werden. 2: Wie? Wenn die Interfaces nicht verwandt sind
und der übergebene Typ das geforderte Interface nicht implementiert, dann ist es doch inkompatibel und müsste schon zur compilezeit abgewiesen werden.
[...] Ich hätte erwartet, dass solche Prüfungen allgemein immer an jeder relevanten Stelle vorkommen, und nicht nur vereinzelt - fast schon zufällig -
geprüft werden. [...] 3: Ich würde voraussetzen, dass zwischen typname und typargumenten keine white spaces sind 4: Das ist gut."** Noch nicht umgesetzt.
Nachgestellt am selben Tag: zur Compilezeit wird `int[]` als `IEnumerable<string>` angenommen (ein Loch); zur Laufzeit wird ein `int[]` als
`IEnumerable<int>` abgewiesen ("Cannot convert a value of type 'Array' to 'IEnumerable<int>'."), ebenso ein `List<IB<int>>` als `List<IA<int>>` mit
`interface IB<T> : IA<T>` - statisch und zur Laufzeit, während `List<Dog>` als `List<Animal>` gilt (Klassen kovariant, Interfaces nicht).

**Besitzer, 20.12.2026** (wörtlich): **"Ja lass uns das bitte so angehen. Erst definieren wir klar, wie wir uns typisierung, typprüfungen usw
feststellen, und (auch wichtig) welche sonderfälle es gibt. Damit meine ich Wertetypen, Arrays, Puffer, usw. [...] Natürlich sollte IB auch an IA
angehen, wenn \"interface IB : IA\""** - also: erst Grundsätze der Typisierung und eine Inventur aller Prüfstellen, dann die Umsetzung; ein Interface
passt dorthin, wo ein Interface verlangt ist, das es erweitert, wie bei Klassen.

**Besitzer, 20.12.2026, zu den Fragen Q1-Q10 von [TYPING](spec/TYPING.md)** (wörtlich, Gespräch noch nicht abgeschlossen): **"Q1: Dein Beispiel ist
missverständlich. Im Grunde soll es für das ziel invariant wirken: [...] undefined MethodA(List<Animal> list) //\"sieht\" nur das interface Animal,
egal was list ist [...] //Die Typen können natürlich nach unten hin gecastet werden: dog!Wolf, dog!Animal, wolf!Animal sind logisch auch ungeprüft ok.
animal!Wolf geht nur, wenn animal tatsächlich einen Wolf enthält -> braucht eine Prüfung. MethodA(new List<Dog>()) //OK [...] MethodA(new List<Box>())
//BAD MethodB(new List<Dog>()) //OK MethodB(new List<Wolf>()) //OK MethodB(new List<Animal>()) //BAD [...] MethodC(new List<Dog>()) //OK
MethodC(new List<Wolf>()) //BAD [...] Q2: Das Verhalten ist auch dasselbe, wenn es nicht das Typargument, sondern der Typ direkt ist Q3: Puffer sind
IEnumerable<byte>. Bei Wertetypen gibt es keine Kovarianz. Wo es keine Referenz ist, können einzelne byte natürlich implizit an int übergeben werden.
Listen und arrays mit wertetypen sind in keinem fall mehr kovariant. auch nicht byte zu word oder umgekehrt. Copy und flat funktionieren bei jeder
zuweisung, oder? Wir könnten erlauben, copy/flat einen zieltyp mitzugeben, wie bei einem cast. dieser würde dann explizit und geprüft die liste oder
das array zum zieltyp konvertieren: [...] byteList = copy!List<byte> intList //Wirft, sobald ein Wert den rahmen sprengt [...] intList =
copy!List<int> byteList //Sollte auch ohne Prüfung des Rahmens zu kopieren sein intList = copy! byteList //Zieltyp wird zur compilezeit implizit
aufgelöst Q4: Kontravariant bedeutet, ich könnte einer lambda, die einen Dog erwartet, ein Animal geben, aber einer Lambda, die ein Animal erwartet,
keinen Dog? Sollten wir da nicht auch kovariant sein? Q5: Ja Q6: Lambdas nicht, arrays wären aber sinnig, da sie ja von IEnumerable<> abstammen
sollen. Q7: Das wäre sinnig. Sollten wir bitte so machen. Q8: Wie gesagt als einfache Zuweisung ja, als Referenz (auch in Listen/Arrays) nein. Q9:
Genau. Wo die Breite nicht unbedingt passt, muss gecastet werden. Q10: Gerne. Der Vorschlag der exakten Typargumente müsste durch meine Vorschläge
erfüllt sein. Das soll definitiv so geprüft werden."**

**Besitzer, 20.12.2026, Fortsetzung** (wörtlich): **"Q1: Ich habe das nicht weit genug durchdacht. Wir sollten sowas lieber generell invariant
machen und mit declaration site variance arbeiten. Was meinst du? Das dürfte deutlich sauberer, sicherer und schneller werden. Q2: Ändert sich mit
der Änderung von Q1 natürlich. Q3: 1: Ja, aber das sollte sich erschließen lassen. Das negierende ! sollte auch nicht irgendwo mitten in der wildnis
stehen. 2: Jap. 3: (y) Q4: Ändert sich auch mit Q1 Q6: Rein theroretisch müssten wir immutables einführen, um das sauber zu haben. Das sollte man
nochmal durchdenken. Puffer sind definitiv class, bei strings bin ich zwiegespalten. Q9: Ja. Zum casting: Ich weiß nicht, ob wir da schon int-breiten
angeben können. das wäre wünschenswert, und syntaktisch durchaus möglich: wert!int[8] => cast in 8-bit int wert!int[] => cast in int-array
wert!int[8][] => int 8-bit int array Word zu int sollte nur noch explizit gehen. Wenn die gleiche breite klar ist, kann der compiler die prüfungen ja
auslassen."**

Darauf vorgeschlagen: grundsätzlich invariant; Varianz deklarieren nur Interfaces (`out T`/`in T`, an der Deklaration geprüft) und die eingebauten
Lambda-Typen (Parameter `in`, Ergebnis `out`); Arrays invariant, aber `IEnumerable<out T>`; ein neues `IReadOnlyList<out T>`. **Besitzer, 20.12.2026**
(wörtlich): **"Q1, Folge 1: Ja, gerne. Eine IReadOnlyList wäre in dem Kontext sinnvoll. Q3: Gemeint war das so: * copy !x //kopiert das negierte x
* copy! x //kopiert castend * copy ! x //macht keinen sinn und ist ein Fehler. \"!\" muss präfix oder suffix sein"**

**Besitzer, 20.12.2026** (wörtlich, zu den offenen Punkten von TYPING.md 7): **"Q6: machen wir dann erstmal so. Q9: Wir könnten \"$\" als zweiten
cast-operator einführen, um zu truncaten: byte x = intValue$byte byte x = intValue$ Schneidet entsprechend byte x = intValue!byte byte x = intValue!
Wirft dann Man könnte auch die Pipe (|) nehmen, aber da scheint mir optisch nicht klar genug"** - ein String ist vorerst kein `class`; `!` prüft und
wirft, `$` schneidet ab.

**Besitzer, 20.12.2026** (wörtlich): **"Den Vorschlag finde ich gut. Die Regel \"! muss suffix oder präfix sein\" soll allgemein, also auch beim cast
gelten. Auf $ sollten wir das auch ausweiten, genau. Dann plane gerne schonmal die Umsetzung"** - damit gilt TYPING.md 4.2.1 (auch `float` → `int`,
`char`, `copy$`/`flat$`), und `!`/`$` stehen nie allein (`x ! int` ist ein Fehler).

### Nachtrag 19.12.2026 (2): the raw form is `List<any>` - it does not go where a type argument is fixed (option 1)

(In English like the entry below.) **Question**: the open "design question, not built" of the entry below - a raw `List` fitted every `List<T>`
declaration, so a `new List()` with a string in it could be passed as a `List<int>`; three ways to close it were named there.

**Decision of the owner, 19.12.2026: option 1** - **"Setze Option 1 gerne um, das ist die einzige ordentliche Weise. Die untypisierte Liste ist im Grunde
genommen ja wie eine List<any> zu sehen."**

**The rule, as built.** The raw form of a generic class or interface is the class with every type argument `any`: `new List()` and `List xs` are a
`List<any>`. It does not go where a type argument is fixed - a `List<int>` takes no `new List()`, as it takes no `List<string>` - for variables, fields,
parameters, return values, and for values that come through `any` at run time; for each type argument (`new Dictionary<string, any>()` is no
`Dictionary<string, int>`). The other direction stays as it was: a `List<int>` goes where `List` or `List<any>` is declared, and a generic method takes the
raw form for its `List<T>` (T is `any` there). Generic methods with inferred type arguments and literals are unchanged.

- **Known to the type checker** (a `new` - `List<int> l = new List()`, an argument, a return value, a field initialiser -, `new List<any>()`, or an object of
  a class that is not generic itself and gives its base no type arguments, `class RawBag : List`): an error in both modes, with the code of the place
  (`TC001` variable/field, `TC002` argument, `TC003` return value), the same as `List<string>` into `List<int>` - "Cannot assign a value of type 'List' to
  'a' of type 'List<int>': 'new List()' makes the raw form, a List<any>, and an object keeps the type arguments it was made with - write 'new List<int>()'"
  (for a `RawBag`: "every 'RawBag' is a List<any> (the type arguments its class gives 'List') - give the base its type arguments (': List<int>')").
  `typechecker1.c` CheckRawFormAssignable.
- **Known only at run time** (a variable, field or parameter declared `List` or `List<any>`, a value of type `any`): the check of the type arguments of D10
  in the VM and natively alike, catchable, with the message of D10 and a hint - `ArgumentException` "Parameter 'l' is of type List<int>, not List<any> (the
  raw form 'new List()' is a List<any>: write 'new List<int>()')." (`vmTypeArgsFit`/`vmTypeArgsFailed` in vm_run.c, the `ClassGuard` of the generator and
  `guardTypeArgsFailed` in fire_rt.h; "no type arguments" and `any` count as `any`, a wanted `any` takes everything). A local or a return value whose static
  type is the raw form and whose declaration fixes a type argument (`List raw = ...; List<int> l = raw`) now gets that check at run time
  (fcGuardNeeded: a static `List` no longer counts as proven for `List<int>`).

**Reach: which classes.** Every generic class and interface: `List`, `Dictionary`, `HashSet`, `KeyValuePair`, `Channel`, `Query` (linq), the
generic classes of the packages and of the program (`Box<T>`), and a class derived from a raw form (`class Bag : List` is a `List<any>`). The type
checker applies it to interfaces too (`new List()` into `IEnumerable<int>`); at run time the type arguments of an interface are not checked (as
before: an object has no type arguments for the interfaces it implements, `IEnumerable<int> e = anyList` checks only that it is one), and a type argument
of a type argument neither (`List<List<int>>` checks that an element is a `List`).

**Adapted** (the places that broke - statically or at run time in the tests): 51 places in 14 packages - linq 16 (`new Query<T>`/`<R>`/`<int>` in
From, FromOwned, Range and the operators, `new List<T>` in Distinct and ToList, a helper `Owning` for the eager operators), reflection 6 (`List<Member>`
for `All`, `Filter`, `Fields`, `Properties`, `Methods`, `Constructors`), filesystem 5 (`List<string>` for `GetFiles`, `GetDirectories`,
`GetFileSystemEntries`, `Entries`), circuits.ui 4, data.memory 3, setup 3, assistant 3, data 3 (the navigation lists of Join/Many are now made with the
type of their field: `Data.Loader.ListOf`), data.mysql 2, dialogs 2, data.postgres 1, http.pages 1, ui 1, ui.docking 1; spark none of its own (its
`56_espidf.fire` broke through filesystem's raw `GetDirectories`); one test case (4160) and one docs example (docs/ui/menus.md). Test cases that rested
on the old behaviour and were adapted: 3690 (D10: `new Bag()` into a `Bag<int>` now refused), 5548/5549, 5552-5554, 5555, 5558 (a raw list was the way
to bring a string into a `List<int>`; 5555 and 5558 now bring it through an `IEnumerable<T>` of their own), types/0920, 4280 (`Select<int>(g => g.Key)`:
the key of a group is `any`; the lists of `Select` are typed now). New: native 5559/5560,
types 3095-3097.

Found on the way and fixed: the VM did not know the length of type arguments that the run time interned (a `List<int>` field filled by JSON looked raw,
`vmTArgsLen`); the type argument `R` of a generic method with a parameter `R lambda expression<T>` was not inferred from the tree's body (data's `Select`
gave a raw list).
Open (not decided here): the type arguments of interfaces at run time; type arguments of type arguments (`Json.Deserialize<List<int>>` gives a
raw list, `List<List<int>>` takes one); many public functions of the packages still return a raw `List` (they fit `List` and `List<any>`, not `List<T>`).

**Nachtrag, the same day: the lists of the packages are typed.** The owner on the open point above: **"Es wäre schön, wenn die typisiert werden"**. Every
public or protected member of the packages whose type was a raw generic (return values, fields, properties) now names its type arguments - 97 members
in 27 packages: data 16, ui 15, linq 9, circuits.ui 6, ui.docking 6, scene3d 5, devices 4, assistant 4, circuits 3, data.memory 3, usb 3, audio 2,
filesystem 2, graphics 2, http.pages 2, i2c 2, setup 2, wifi 2, ai 1, ai.agent 1, data.sqlserver 1, dialogs 1, gpio 1, http 1, mcp 1, net 1, spi 1
(`List<string>` for names, `List<Usb.DeviceInfo>`, `List<Device>`, `List<Data.SchemaTable>`, `List<int>` for numbers, ...; the `new` inside with them).
Where the elements are of any type by nature it is written `List<any>` (`Query<any>`, `IEnumerator<any>`): `db.QueryList`/`db.All(typeName)` (the class
is named at run time), the rows and parameter values of data and data.memory, the lists a control shows (`ItemsSource`, `Items`, `Rows()`,
`CollectionView.Source`), `PropertyItem.Targets`, linq's `SelectField`/`SelectProperty`/`SelectMember`/`SelectMany`. Parameters stay raw (a raw parameter
takes every `List<T>`). Found on the way: `TouchingIn` of scene3d.physics read `o.h` (the field is `H`) - hidden by the raw list, an error now, fixed.

### Nachtrag 19.12.2026: die Laufvariable von `foreach` über eine `List<T>` ist ein `T` - geprüft wie `T v = element`, in VM und nativ (Option (a))

(Written in English like the docs; the older entries of this file are German.) **Question** (docs/BENCHMARKS.md "Teil 4", open question of the spec): the type
checker has always given the loop variable of `foreach (v in xs)` the element type `T` of a `List<T>` or an `IEnumerable<T>`, but at run time nothing held it
to that: a raw `List` fits a parameter `List<int>`, so `v` could be a string, and the VM printed `total + v` as `"1b"`. Natively the variable stayed a dynamic
`Value` (only a `List<int>` the function made itself gave numbers, Teil 4). The options were (a) check it like a typed declaration `T v = element` in the VM
*and* natively, (b) a hinted check natively only, like `l[i]` of SPEC 5.8.1 (VM and native would differ for raw lists), (c) as built (only lists the function made).

**Decision of the owner, 19.12.2026: option (a).** The loop variable of `foreach` over an expression whose static type is a `List<T>`/`IEnumerable<T>` (T not
`any`) behaves like `T v = element`: the same run-time check a typed variable gets when it takes a value of type `any`, the same exception and message in the
VM and natively. Examples:

```fire
class H { public static int Sum(List<int> l) { int total = 0; foreach (v in l) { total = total + v } return total } }
List raw = new List()
raw.Add(1); raw.Add("b")
print(H.Sum(raw))   // ArgumentException "Variable 'v' is an int, not String." at the line of the foreach (before: 1b)
// a List<Dog> holding a Cat: "Variable 'd' is of type Dog, not Cat."; a List<float> with an int element: v is the float (`float v = 1`);
// a List<string> with a 5: v is "5" (`string v = 5`); a List<int> with undefined gaps (RemoveAt, Add(undefined)): undefined passes, as into `int v`
```

Why: one rule for every way a list comes (local, parameter, field, return value, a derived list with its own `operator[]`, any class that implements
`IEnumerable<T>`) and the rule of a typed variable that the language has already, so the static type of `v` is what the program sees at run time; VM and
native are the same program (the check is an instruction of the bytecode); and natively `v` is a C number for every `List<int>`/`List<float>` (BENCHMARKS "Teil 5":
listparam -8 % instructions with gcc -O2, -13 % with gcc -O0, -12 % with TinyCC; the time with gcc -O2 as before - it took the generator's check by value,
`guardSlotV`, for that: with `guardSlot(&v)` the slot stayed in memory and the loop took half again the time).

Precisely, as built (SPEC 5.8 "Type arguments in declarations", TYPES.md "The loop variable of `foreach`"):

- It applies by the static type of the expression; a raw `List`, `any`, or an enumerator whose elements have no known type stay dynamic, unchecked. Arrays and
  strings keep their rule (their elements are typed by the array). Elements typed as an array or a lambda are not checked (no local declaration checks those).
- A number takes the unit demand of the type argument: `int`/`float` (no unit) refuse an int in cm with the `UnitMismatchException` ("Expected unit 'unitless',
  got: cm.") - as a parameter `int x`, `T w = x` in a `Box<int>` and `List<int>.Add` do; a local written `int v = e` keeps the unit of its value instead, but the
  `T` of the loop variable is the type argument, and a `List<int>` holds unitless ints. `int : cm` converts into cm, `int : any` keeps the unit.
- `undefined` passes exactly when `T` can hold it, as into `T v` (clarification of the owner, 19.12.2026: **"Undefined ist als Element ja nur erlaubt, wenn
  der Datentyp es halten kann."**). A type argument cannot be `defined` (`List<defined int>` does not parse), so the `T` of a `List<T>`/`IEnumerable<T>`
  always takes it: no list with `undefined` gaps (`RemoveAt`, `Add(undefined)`) throws where it did not; `total + v` with such a `v` is the exception of `+`
  as before. A `defined` element type could only come from the `defined int GetCurrent()` of an enumerator of its own, whose return is checked already
  ("Return value of 'GetCurrent' is an int and never undefined.") - no element that T cannot hold reaches the loop variable today.
- An assignment to the loop variable in the body is checked the same way (`v = other` with a string: the same exception).
- **A destroyed element passes**, unlike `Dog d = deadDog` (the `DestroyedException`): SPEC 2.5 has always said that enumerating a container (`foreach`,
  `Keys`, `Values`) gives its dead elements without an exception and only a typed declaration of one throws - the cases 0992, 2390, 4870, 4876 and 4877
  (sweeps of `is alive`, channels of records, lists and dictionaries with destroyed objects) would have thrown where they ran. Kept as it was, not decided
  by the owner (open question in the report of 19.12.2026): should the loop variable over a `List<Dog>` be the `DestroyedException` for a dead element,
  like the declaration? A dead object's class cannot be told any more, so a destroyed `Cat` in a raw list passes as well (case 5558).

**Where an element of the wrong type gets into a typed list today (examined 19.12.2026, after the owner's addition "die Sprache soll halbwegs
typsicherer werden").** A real `List<int>` (`new List<int>()`) is closed: `Add`, `Insert` and `l[i] = x` check the value against `T` - also through
`any` (`any a = l; a.Add("s")`) and in VM and native alike ("Parameter 'value' is of type T (int), not String."); `RemoveAt` and `Add(undefined)`
leave `undefined`, which an `int` holds; a type argument cannot be `defined` (`List<defined int>` does not parse), so there is no list whose `T` cannot
hold `undefined`. The one way in is the **raw form**: `new List()` checks nothing, and a raw `List` fits every `List<T>` declaration (5.8: "a raw form
fits every instance of the class"; `List<int> l = rawList`, a parameter `List<int>` given a raw list) - its elements then are whatever was added.
`foreach` now refuses them at the loop variable; `l[i]` gives them as they are, in the VM and natively (`List<int> r = raw; r[0]` is the string). Closing it is a
design question, not built **(decided 19.12.2026: option 1, see the Nachtrag (2) above - the raw form is a `List<any>`)**: (1) a raw list does not fit `List<int>` at run time (the declaration's check of the type arguments, D10, treats "none" as a
mismatch) - simple and O(1), but every place that passes a `new List()` to a typed parameter breaks until it writes `new List<int>()` (the packages and
spark have such places; not counted); (2) the check at the boundary walks the elements of a raw list once (O(n) per assignment or call - measurable on
big lists, and the list can change afterwards through another reference); (3) leave it, and check where elements are read (as `foreach` does now; `l[i]`
would need the same check in the VM, `T x = l[i]` has it already). A raw list that becomes typed for good on its first typed use (it takes the type
arguments) would be a fourth, with the question what happens to elements already in it.

Found on the way and fixed (a bug, not a change of the spec): the VM gave `new Inner<T>()` in code that a class `D : Box<int>` inherits the type arguments of the
object itself (none) instead of the `int` its class gives the base (TYPES.md); natively it was right. So the `ListIter` of a class derived from `List<int>` was a
`ListIter<any>` in the VM, and its `GetCurrent` let a string through that the native program refused (case 5557).

Tests: `tests/cases/native/5552` (release), `5553` (debug), `5554` (`-D listgeneric`), `5555` (uncaught, stack trace), `5556` (the C: one test per element, the sum
a C number), `5557`, `5558` (destroyed elements); 5548/5549 changed (a raw list with a string in a `List<int>` parameter and a reassigned `List<int>` local now throw at the string).

### Nachtrag 18.12.2026: die ESP-SDKs gehören in einen Pfad ohne Leerzeichen und Klammern (`C:\Espressif`, `~/esp`), spark warnt vor einem Pfad mit Leerzeichen

(Written in English like the docs; the older entries of this file are German.) **Finding.** The ESP8266 debug on Windows failed at the flash with `python.exe: can't open file
'C:\\Program': [Errno 2] No such file or directory` and *The flash failed (idf.py exit code 2)*. The command spark builds quotes every argument correctly (tests of `espidf_tests.fire`);
the cause is the place of the SDK: the setup wizard put ESP8266_RTOS_SDK into `C:\Program Files\spark\Toolchains\esp\v3.4\ESP8266_RTOS_SDK`, and **ESP8266_RTOS_SDK v3.4 - the last release, there
is no newer state that fixes it - and ESP-IDF before 5.0 do not take a space in their path** (the path is split at the space when `idf.py` calls esptool and CMake). Espressif's
guide for Windows asks for 5.x as well: no spaces and no parentheses in the path of Python and ESP-IDF, at most 90 characters. Open Watcom and the other targets of `Toolchains` do not mind a space.

**Decision of the owner, 18.12.2026:** **"Ja, Espressiv und eine Warnung sind ok"** (to: the ESP SDKs into `C:\Espressif`, the place where Espressif's installer EIM keeps its tools, and a warning
for what is installed already). Implemented as:

1. **Rule for the place** (`TargetSetup.EspPlaceFor`, `tools/spark/app/Targets.fire`; pure, the system is a parameter): the SDKs of the ESP family (ESP-IDF, ESP8266_RTOS_SDK) go into
   `Toolchains/esp/<version-or-tag>/...` only when the path of the SDK there has **no space, no parenthesis** (and on Windows is **at most 90 characters**) and `Toolchains/esp` can be written
   (a real try, as before); else into **`C:\Espressif`** (Windows) or **`~/esp`** (Linux, macOS) under the same conditions; else the page asks for a folder (the field *Folder for the ESP
   SDKs*, kept in `spark.targetFolderEspRoot`), which is checked - **a folder with a space or a parenthesis is refused, not confirmed** (the simplest consistent rule: the wizard never installs
   where the SDK cannot run; a user who really wants such a folder sets the SDK by hand in the options, where only the warning applies). The folder `Toolchains` stays what it was for Open Watcom and
   Python; Python and Espressif's tools stay where they are. The lookups look at the new places as well (`C:\Espressif\*\esp-idf`, `C:\Espressif\*\ESP8266_RTOS_SDK`, `~/esp` was there) and the
   Python of the wizard in `Toolchains/python` is found for an SDK outside of `Toolchains` (`EspIdfInstall.Python`). An ESP8266_RTOS_SDK installed into a folder the user named
   sets `spark.idf8266Path` when it is empty (an ESP-IDF is found through EIM's record).
2. **Warning for what is installed already** (`EspIdf.PathWarning`, `FlashHint`): before a build or a flash with an SDK whose path has a space or a parenthesis (`DebugEsp32` through
   `OnBuildLine`, `DebugRun` through `OnOutput`) spark says why and what to do - strict for ESP8266_RTOS_SDK and ESP-IDF before 5.0 (or of an unknown version), soft ("Espressif recommends")
   for ESP-IDF 5.0 and later - and **goes on**; when the flash then fails the message says *- the SDK path contains a space: <path>*.

Docs: `docs/targets/esp8266.md` and `esp32.md` ("A path with a space"), `docs/tools/spark.md`, `docs/tools/first-steps.md`, `docs/spark/SERVICES.md`. Tests: `EspIdfTests.PathRule`, `PathWarnings`, `ResolveNotes`,
`RunWarnings`, `WizardPython`, `Usual`, `Patterns8266`; `TargetSetupTests.EspPlaceRule`, `EspNotInSpacedToolchains`, `EspFolderAsked`. Open (ROADMAP_IDE.md): whether ESP-IDF 5.x runs for good from a path with a
space (untested), and the Python of the wizard in a `Toolchains` under `C:\Program Files`.

### Nachtrag 17.12.2026 (4): `this.field = try take value` im Setter und ein frisches Objekt an eine Property mit Probe

(Written in English like the docs; the older entries of this file are German.) Two bugs of the implementation, not changes of the specification: (1) `this.f = try take
value` in a property setter did not take a new object written in the call (`ed.Lexer = new FLx()`) natively (a `DestroyedException` at the next use), while the VM did;
the setter's value travels in the hand-over list of the accessor, not in the argument list the `try` looked at - fixed in the generator (`MYARGS` of a setter is that list).
(2) In the VM a property with a probe (every property of an element in a running window has one, `Reflect.ProbeAll` of the root) did not hand a new object to the setter:
the assignment went through `vmProbedSet`, which called the setter without the hand-over that the unprobed assignment does, so `value is from this` was false and the object died
at the end of the statement. Decisions of the owner on 17.12.2026, as given: **"Hier sollte `try take` eigentlich funktionieren"** (the setter form `this.field = try take
value`, instead of `this.lexer = value` + `try value.TakeTo(this)`), and on the probe: **"`new X()` direkt an die Property sollte eigentlich übernommen werden"**; and: **"Frische werte werden immer mit besitz übergeben. und das ziel sollte hoffentlich darauf gerüstet sein, den besitz passend zu behandeln."** - fresh values
are always handed over with their ownership (like a fresh argument or a returned value), and the target deals with the ownership as it fits: `try take value` takes it,
a setter that does not take it lets it die once the probes have heard of it, a variable of the caller is never handed over. Implemented as: the assignment to a probed property
hands the value over like the unprobed one (`vmSetterHand`, `vmProbedSet`) and keeps what the setter did not take alive until the probes have run (as native); the setters of
the interface (`Lexer`, `ItemsSource` of the list controls, combo box, stepper and data grid, `DataContext`) and of scene3d (`Texture`, `EmissiveTexture`, `Material`) write
`this.field = try take value`. Tests `tests/cases/native/5544` (try take in setter, method, constructor, interface, `any`, lambda), `5545` (probes) and `5546` (controls
in a running window). The sentence "a new object in the assignment is not taken after the first picture" is gone from the docs.

### Nachtrag 17.12.2026 (3): Ausnahmen im Abbau am Programmende werden verschluckt (Debug meldet sie), nie zugestellte Thread-Ausnahmen werden gemeldet, `terminate` hängt nicht mehr, Speicher der VM-Threads

(Written in English like the docs; the older entries of this file are German.) Follow-up of (2) above. Decisions of the owner on 17.12.2026, as given:

- **Exceptions while the program is torn down.** The open question of (2): what "`catch` handlers and the like" should mean for a destructor that throws at the end - a global handler does
  not exist (checked: the language has `catch threads` and `catch terminate` only, nowhere a `catch global`; the parser knows nothing else). Owner: **"Müsste da nicht der catch globals einspringen?
  andererseits wäre der zeitpunkt sehr unsicher, um überhaupt noch code auszuführen. meinetwegen können wir die exceptions verschlucken, im debug müssen die allerdings noch gemeldet werden."**
  Implemented: an exception that is thrown while the program is torn down and that nothing catches - a destructor of the globals at the **normal end**, and every further exception **after
  the program failed already** (a destructor, a `finally` on the way) - is **swallowed**: no message in a Release build (VM mode Release/Performance, native `-m release`/`performance`), one line on
  the error output in a Debug build (VM mode Debug, native `-m debug`: `FIRE_DEBUG`): `(dropped while the program ends: Unhandled exception of type 'Boom': text)`, without a stack trace
  (`reportDroppedAtEnd`; the VM asks `fire_vmDebugMode`, the native build `FIRE_DEBUG`). The rest of the teardown goes on, the other destructors still run. **The exit code is what it
  would have been without the swallowed exception:** 0 at a normal end (also 0 where (2) said 1), 1 after an exception that nothing caught before, the code of `terminate` after a
  `terminate`. The **first** exception that nothing catches in the main program is reported in every mode, as before. A swallowed exception is **destroyed at once** (its destructor runs, what it
  owns goes; before it was linked to the global scope that was being destroyed already and its destructor never ran). Native: `fire_failEnd` no longer sets `g_failExit` or asks the
  threads to leave for an exception of the teardown (`first = !g_failExit && !g_halting`); the exit code of a program without threads is `g_failExit` alone (it was `g_unwind.active || g_failExit`, and the unwinding of the swallowed
  exception is still on at the end). VM: `vmUnhandledFn` sets `vm->failed` only for the first one. Changed by it: `.expected` of 5528 (+ `~Boom from a destructor`: the swallowed exception is
  destroyed) and `.unhandled` of 5528 (the second report is gone), 5529 renamed (it was "reported ... exit code 1"), `.expected` (+ three `~Boom from ...` lines) and its `.unhandled` is deleted, the
  title is "Ende:" (a case that ends with exit code 0). New: vm-life 0152 (Debug: the line is there), 0153 (Release: it is not).
- **Exceptions of threads that nobody took.** Owner: **"Das wäre gut."** (reporting them) Implemented: every exception of a thread or job that reaches the end of the program without a handler
  (`pendingExcReportAll`) is reported on the error output like an exception without a matching handler (Release and Debug; the line of its thread ends the trace), destroyed with its destructor
  and what it owns, and makes the exit code 1. The same code in the end of `mainFinish` (native, VM) and - consistent now - in the VM when a fatal error left `mainFinish` (`fire.c`
  settles the threads first, then reports before the globals are destroyed; `vmThreadsEnd` keeps the silent `pendingExcClear` only for what comes after the 10 s it waits for threads). Once the
  **program has failed** (an exception that nothing caught, or a handler of `catch threads` that threw) no handler is called any more: the exceptions that come then - typically those thrown on
  the way out by the threads that `terminate(1)` told to leave - are reported and destroyed. (This is the case that let the program wait for ever, see the next item.)
- **`terminate` that did not end.** Owner: **"Das sollte nicht passieren, darum müssen wir uns noch kümmern."** Cause (VM and native, also in the old build): the `catch threads` handler is called at
  the end of the main program while `terminate` is on its way - and the signal interrupted it at its first call (`pollSlow`: `terminateRequested()` -> `startLeave`), so the handler never
  ran, the unwinding stayed on and `deliverThreadExceptions` (it does nothing while something unwinds) left the exception in the queue: `fire_mainDone` waits for an empty queue, for
  ever. It happens when a thread throws while it leaves (a `finally` that throws, an exception that arrives after `terminate`): `fire { try { Sleep(10 s) } finally { throw ... } }`, then
  `terminate(3)`. The same wait for ever with two exceptions without a handler: the first started the end, the second stayed in the queue. Fixed: the handler (and the destruction of the
  exception) runs with the signals off when `terminate` is requested (`g_leaving`, as `catch terminate` does), and `fire_mainDone` reports what is left when the program failed. Tests 5534-5536.
- **Memory of a VM `fire` thread (RSS).** The investigation measured about 76 KB per thread. Found: (1) a **leak** - the stack of the crash handler (`sigaltstack`, 64 KB, `fire_guardThreadAltStack`)
  of every system thread of its own (VM `fire`, `fire dedicated` of a program without tasks) was never freed: **64.6 KB for every thread that ended** (20,000 threads one after the other: 1,273 MB; now
  `fire_stackGuardEnd` at the end of the thread: 0 bytes). (2) The blocks of a strand - the stack of values (1 MB) and the frames (about 2 MB) - came from `malloc`/`calloc`: glibc raises its mmap
  threshold after the first free and then serves them from the arena of the thread and **writes zeros into all of it**, and the arenas keep it: **330-480 KB resident for every live thread**
  (2,000 threads: 900 MB). Now `vmBigAlloc` (`mmap`/`VirtualAlloc`, pages that cost nothing until they are touched, `munmap` at the end): **6-9 KB for every live thread** (native tasks 6 KB, native `fire dedicated`
  11 KB). Not changed: the 8 MB default stack of a system thread (virtual, only the touched pages count), the arenas of glibc (`M_ARENA_MAX`: no effect once the blocks are mapped),
  Windows has no arenas (the blocks come from `VirtualAlloc` there - same effect as the mapping). Test native 5537 (only the leak of ended threads: starting hundreds of waiting threads takes minutes - every thread that ends wakes every waiter - and the cost per live thread cannot be told from the noise at a number a test can afford; the numbers above are from hand measurements with 800-2,000 threads). 16,000 live threads were not measured again (starting them took minutes).
Tests: native 5534 (terminate while a thread throws in its `finally`: the handler still gets the exception), 5535 (two exceptions without a handler, the second after the failure), 5536 (a handler that
throws, one exception waiting, one coming after), 5537 (memory of ended threads), 5528/5529 changed as above, vm-life 0152/0153. Docs: SPEC 7.6, `14-exceptions.md`, BYTECODE.md, NATIVE_BACKEND.md, THREADING_DESIGN.md.

### Nachtrag 17.12.2026 (2): die Ausnahme eines Threads oder Jobs gehoert dem Handler des Wartenden; ein Destruktor, der am normalen Ende wirft

(Written in English like the docs; the older entries of this file are German.) Follow-up of the entries of 16.12. and 17.12.2026 (item 3 there: "the exception of
a `fire` thread or job stays with the global scope of its thread until the program ends" - a leak of about 700 bytes per throw natively and in the VM, measured
with 50,000 throws of a job, 20,000 of a thread; and the `handover` objects of a failed thread were never destroyed natively and only at the end of the program
in the VM). Decisions of the owner on 17.12.2026, as given:

- Owner, on the move to the waiting side: **"Können wir gerne zum wartenden verschieben, wie du planst."** The exception goes to the scope of its `catch threads`
  handler, like `await on` / `await actor.M()` (`reply->travel`, `replyCrossTree`) already do. On the objects of a failed thread: **"Die Destruktoren von handover
  objekten in fehlgeschlagenen threads sollten auch laufen. genau."** On what the exception contains: **"Im fall der nicht gefangenen exception wird der thread ja
  sowieso zerstört. dann können wir enthaltene objekte auch mit zum handler-scope verschieben"** - the objects it owns and its strings (as copies) go with it. On the
  rest that nobody took when the program ends: **"Ja setze das bitte auch um"** (destroy it, without a message). On the order of the handlers (the first that
  matches, as before): **"Klingt so erstmal logisch"**. The handler is a catch block: `take e` works, `keep = e` without `take` is a `DestroyedException`, the Debug mode
  of the VM warns as in vm-life 0150.
- **Mechanism.** `threadUnhandled`/`jobUnhandled` no longer link the exception into the global scope (`takeGlobal`) and no longer put the global scope of the thread
  into a graveyard (`graveyardAdd`, `g_graveyard`, `g_threadFailed` are gone: the global scope of a failed thread is destroyed in the usual way, destructors run, in
  the VM and natively). The exception (already unlinked from its owner by `excTravel`) gets its strings copied for the main program (`replyCrossTree`) and waits in a
  list of the thread (`g_exitExc`; of the job: `g_jobExc`) **until the thread has ended completely** (`threadEntry` after its body: scopes, global scope, `handover`
  objects) or the job's scopes are gone (`runJob`), and only then goes into the queue `g_pendingExc` (a ring with a head index now, no `memmove`).
  **Why only then:** the handler runs on the main program at its next safe point; if the exception were visible earlier, a reference of the exception to an object of the
  thread (`this.seen = mine`) would be read while the thread destroys it (a data race), and the order of the output (thread objects, then handler) would depend on timing.
  Now the thread is over first: such a reference is dead in the handler (`DestroyedException`), always. `deliverThreadExceptions` calls the handler like a catch block
  (`excCatch` into a scope of its own, `leave` after the call, in the VM the scope is marked like the VM's scopes: Debug warnings); the exception dies with the handler:
  destructor, then what it owns. `kept = take e` takes it out.
- **No `catch threads` handler matches:** reported, then the program ends like at an exception that nothing caught in the main program (`fire_failEnd`, VM:
  `fire_vmMainFail` with `startLeave`): open scopes, globals with destructors, the exception last, exit code 1. Before: report and `exitNow(1)`, no destructors.
- **Rest at the end of the program** (the program is aborted while exceptions wait): `mainFinish` waits for threads and their exceptions (as before) and then
  `pendingExcDiscardAll` destroys what is left **with the destructors of the exceptions** (consistent with the uncaught exception, whose destructors run), without a
  message; the VM, if the end is a fatal error, drops them quietly (`pendingExcClear`, no destructors: the runtime is gone). This case is hard to reach: the end of
  the program delivers every exception to a handler first, so the rest is a safety net (no test can make it happen without a race). **Superseded by (3):** what is left is reported, in the VM too.
- **VM threads:** the system threads of a program without tasks (the VM, `fire dedicated`) are joined as soon as they have ended (the next `fire` does it,
  `ThreadSlot`); before, the VM kept every thread until the end of the program and ran out of threads after about 60,000 (`could not start a thread`).
- Measured (bytes per throw, resident memory over 50,000 jobs / 20,000 threads, with a message string and a detail object): job native 670 -> 1, job VM 705 -> 0,
  thread native 853 -> 3. VM threads cannot be measured this way (the allocator of the system threads keeps its memory); the tests count the objects that are alive.
- **Destructor that throws at the normal end of the program.** Owner: **"Da sollte eigentlich auch noch alles an catch handlern und co laufen, was mit der
  exception zusammenhängt."** Implemented as the most reasonable reading: at the normal end there is no handler left that could take the exception of a
  destructor - the `try` blocks of the program's functions are gone, `catch threads` is for threads, `catch terminate` for `terminate`, the global scope has none -
  so the exception is treated like one that nothing caught: reported (message and trace), the rest is destroyed with the unwinding switched on (the other
  destructors still run, a second exception from a destructor is reported and dropped, no loop), exit code 1 (also after a `terminate`). **Superseded by (3):** it is swallowed (Debug reports it), the exit code stays. VM: `vm->ending`, `vm->bottom`
  is armed for the final teardown; native: `throwValueR` calls `fire_failEnd` also while `g_halting`. A destructor that runs inside a function whose `try`
  takes the exception, or that catches its own, behaves as before (that is "the normal mechanisms"). **Unclear, for the owner to decide:** what "`catch` handlers and
  the like" should mean at the end - a global handler for exceptions of destructors at the end of the program (a `catch threads`-like declaration, `catch end(e) { }`)
  does not exist; if it is wanted, it is a language addition. Until then the reading above stands.
Tests: native 5529 (destructor that throws at the end: reported, others run, exit code 1), 5530 (memory: 50,000 jobs and `fire on`, counted threads), 5531 (owner,
destructor order, `take`, a reference without `take`, thread objects, `finally`, `handover`), 5532 (no handler: report and teardown), 5533 (threads still running at the
end), vm-life 0151 (Debug warning). Docs: SPEC 2.1/7.6, `14-exceptions.md`, `13-ownership.md`, `15-threads-and-actors.md`, THREADING_DESIGN.md 6.2, BYTECODE.md,
NATIVE_BACKEND.md, VM_C.md.

### Nachtrag 17.12.2026: finally mit eigenem throw/return, resume aus einer Funktion tiefer, nicht gefangene Ausnahme im Hauptprogramm

(Written in English like the docs; the older entries of this file are German.) Follow-up of the entry of 16.12.2026; its open points (1) and (2) are decided
here, (3) stays. Reasons and scope:

- **`finally` that is left by its own `throw` or `return` while an exception travels through it.** Before: the exception had no owner on its journey, so the
  displacing `throw`/`return` dropped the last reference and it leaked (one object per case). Now: while the `finally` block runs, the traveling exception (and an
  ownerless object that a `return` carries through the `finally`) is linked to the scope of the `finally` block (`FinallyHold`, VM and native, `finallyHold` in
  `fire_rt.h`); at the normal end it is unlinked again and travels on. If the block leaves by its own `throw`/`return`, it dies with that scope. **Destructor
  order (my choice, to be confirmed):** it is the oldest object of the `finally` scope, so it dies before the objects the block declared (a scope destroys oldest
  first, SPEC 2.3). With a `throw` that is during the unwinding of the new exception: the `catch` body of the new exception has run on top of the throw site, then
  the displaced one dies, then the handler scope of the new exception. The alternative - destroying it at the `throw` statement, before the new object is
  thrown - was not chosen: it needs a second kind of destruction point and would change the order against `return`. `break`/`continue` cannot leave a `finally`
  (compile errors E4027/E4029), so the cases are `throw` and `return`; checked in a method, a lambda, a generator and a `fire` thread (`catch threads`),
  nested, in loops, with an exception inside the `finally`: VM and native identical, memory flat over 50,000 rounds (native 5525). The returned object that a
  `finally`'s own `return` replaces got the same treatment (an addition to the request).
- **`resume(value)` from a function below the handler.** The rule is: what counts is the function that calls `resume`. Its own scopes (local, object made there,
  field of an object it owns) and **what it took (`take`) in the argument list of the call** go to the throw site, through any number of calls that pass it
  on with `take`, for methods and lambdas. A value passed in without `take` stays with its owner (`B`) and dies when `B` ends: the throw site gets a
  destroyed object. This answers the owner's question: yes, passing it with `take` to `C` makes it go on to the throw. Corrections: the VM already did this;
  native destroyed the taken value in `finishArgs` of `B` (`finishArgs` now hands the resume value on with `transferTree` while a `UW_RESUME` unwinding is
  active), and a **lambda** call ignored `take` natively (the argument stayed with the caller until its block ended, the VM destroys it at the end of the
  call): `xCall` in `cppgenerator8.c` now takes and finishes the argument list like a method call. That second part is a general VM/native fix (5527). The
  documentation said "or the scope of the function that calls `resume`"; it now names the argument list too (SPEC 7.6, `14-exceptions.md`). Tests: native 5526.
- **Uncaught exception in the main program.** After the report, the open scopes of the throw site and then the globals are destroyed in the usual order, then the
  program ends with exit code 1 as before (SPEC 2.3, 7.6). The exception itself dies last (it is handed to the global scope after the report). An exception
  from a destructor during the teardown is reported and discarded, the teardown goes on, no loop. A destructor that throws at the **normal** end (no earlier
  failure) still ends the program at once, in both engines (unchanged). Crashes are untouched. VM: `vmUnhandledFn`/`fire.c`, no `quiet` any more. Native:
  `fire_failEnd` unwinds with `UW_LEAVE`, `g_halting`/`g_failExit` for the end of `main`, the exit code and the trace of a destructor exception (`<main>` is not
  shown during teardown, like in the VM). **Cost and rule:** native only unwinds when the program uses exceptions, so a class with a `destruct()` now switches
  the exception machinery on (`UseExceptions` in `RegisterTargets`): otherwise an error without any `try`/`throw` (a division by zero) would not run
  destructors natively but would in the VM. A small program with a destructor grows by a few KB of generated C (8 KB to 33 KB in the measured toy example).
  Changed `.expected`: 0660 (the four `free` lines after the report, the old text documented "no destructors") and 5524 (`~Ex99`); new: 5528 and 5525-5527.
- **Still open:** the exception of a `fire` thread or job stays with the global scope of its thread until the program ends (item 3 of 16.12.2026); a callback
  without a waiting caller destroys it after the report as before.

### Nachtrag 16.12.2026: eine geworfene Ausnahme gehoert dem Handler, der sie faengt (kein Parken im globalen Scope)

Anlass: `try { throw new Exception(..) } catch (e) { }` hielt je Wurf rund 210 Byte (nativ) und 240 Byte (VM) bis zum Programmende - das geworfene Objekt ging
beim `throw` per `TakeGlobal` an den globalen Scope (BYTECODE.md "Wichtige Falle"), SPEC 2.1 sagte dagegen "gehoert der catch-Variablen". Bei Fehlerbehandlung in
einer Schleife wuchs der Speicher ohne Grenze; nur `finally` leckte nicht. Entscheidung des Besitzers: "die Catch-Haendler bekommen einen eigenen Scope, dem
die Exception gehoert. Rethrowen gibt den Besitz wie ein Return an den naechsthoeheren Handler weiter. Resume reicht den Rueckgabewert zum Ziel durch,
solange er im aktuellen Scope liegt." Umgesetzt wie folgt (VM und nativ gleich, ein Code in der Laufzeit `native/runtime/fire_rt.h`):
- **Der Wurf nimmt sie an sich** (`excTravel`, vorher `takeGlobal`): sie wird aus ihrem Besitzer genommen - dem Scope der Wurfstelle, der catch-Variablen
  eines Handlers, der sie noch einmal wirft (`throw e`), dem globalen Scope bei den Ausnahmen, die die Laufzeit selbst macht - und gehoert niemandem, solange sie
  unterwegs ist (wie ein Rueckgabewert, `owner` leer). Die Scopes, die das Abwickeln verlaesst, zerstoeren sie nicht. Kein passender Handler in dieser
  Funktion: sie reist mit dem Abwickeln zum naechsten Handler (`UW_RETHROW`, auch durch `finally` - der Wert im Slot des `finally`).
- **Der Handler besitzt sie** (`excCatch`): am Anfang des catch-Blocks gehoert die Ausnahme dem Scope des Handlers (der Scope der catch-Variablen, ein
  eigener je `catch`, immer da - nativ jetzt auch ohne `usesTakeUpwards`). Sie stirbt, wenn der Handler verlassen wird, mit Destruktor (auch die von
  Unterklassen), ihre ObjExt und ihr FireTrace gehen mit ihr. Verlassen heisst wie bisher (SPEC 2.3): der Scope des Handlers endet **nach** den Scopes der
  Wurfstelle (`DeferCatchRelease`, VM `vmLeaveDeferred`), beim Landen. `catch` ohne Variable, mehrere `catch`-Zweige, `catch (Type e)` mit Filter (passt der
  Typ nicht, laeuft die Ausnahme weiter, ohne dass ein Handler sie je besass) - alles dasselbe.
- **Rethrow** (`throw e` im Handler): der Besitz geht an den naechsthoeheren Handler, wie bei `return`: `e` verlaesst den Handler-Scope (`excTravel`), der
  naechste Handler, der passt, besitzt sie. Ein anderer Wurf im Handler mit einem neuen Objekt, das die alte Ausnahme haelt (`new Cause("..", take e)`), ist
  gewoehnliche Zuweisung: die alte gehoert dem neuen Objekt und stirbt mit ihm.
- **Herausnehmen** wie bei jedem Objekt: `return e` im Handler (Besitz an den Aufrufer), `outer = take e` / `outer = e` auf eine Variable eines aeusseren
  Blocks (Besitz wandert nach oben, SPEC 2.1 "Assignment moves ownership up", Hochziehen auch im catch-Block der VM - vorher nur nativ), `h.f = take e`. Wer
  `h.f = e` ohne `take` schreibt, verweist nur auf sie: sie stirbt mit dem Handler und die Benutzung ist eine `DestroyedException` (vorher lebte sie bis zum
  Programmende - das war das Leck).
- **resume(wert)** beendet den Handler **sofort** (die Ausnahme und was der Handler besitzt sterben vor der Wurfstelle, VM: `vmUnwind`, nativ: `resumeHere()`
  im Abbau des catch-Scopes - vorher kam die native Variante nie dazu und liess den Scope offen). Der Wert reist wie ein Rueckgabewert zur Wurfstelle
  (`resumeThrowIn`, `transferTree`): gehoert er dem Scope des Handlers (oder einem Temporaeren darin, auch dem Wert, den ein Aufruf im Handler machte, oder dem
  Scope der Funktion, die `resume` ruft), wird er das Ergebnis des `throw`-Ausdrucks und dort von den Temporaeren der Anweisung uebernommen (`adopt`, jetzt auch
  in der VM); gehoert er einem aeusseren Scope (Variable ausserhalb des `try`, Feld), bleibt der Besitz dort. Ein gespeichertes `e`, das nach dem Ende des
  Handlers `resume` ruft: wie bisher die `ArgumentException` "this exception is not being handled right now" - kein Leck.
- **Nicht gefangen** (superseded by the entry of 17.12.2026: the destructors now run after the report): das Hauptprogramm endet mit der Meldung (kein Abwickeln, kein Destruktor - die VM gibt alles ohne Destruktoren frei, nativ endet der Prozess);
  der Callback, den kein Native erwartet, und die Lambda-Grenze des Hosts (`fire_cbReport`): gemeldet, danach `excDiscard` (zerstoert, Destruktoren laufen);
  die Ausnahme eines `fire`-Threads und eines Jobs gehoert weiter dem globalen Scope des Threads (`threadUnhandled`/`jobUnhandled`: sie reist zu einem anderen
  Thread und der Scope ihres Threads wartet im Friedhof) und stirbt mit dem Programm.
- `await [ a, b ]` (Parser, `__Await.All`): der generierte `catch` gibt die Ausnahme mit `take` an das Array der Fehler (`__fails[__i] = take __e`), das sie
  fuer `throw fails[i]` haelt.
Offene Punkte (nicht entschieden, konservativ gelassen): (1) wird ein `finally` durch ein eigenes `throw` oder `return` verlassen, waehrend eine Ausnahme durch
es hindurch reist, verliert es sie - sie hat dann keinen Besitzer mehr und wird nicht freigegeben (je Fall ein Objekt, wie vorher: damals im globalen Scope bis zum
Ende); (2) `resume` mit einem Wert, der einer Funktion zwischen Handler und der Funktion, die `resume` ruft, gehoert (A ruft B, B ruft C, C ruft `e.resume(x)`
mit einem Wert von B), zerstoert ihn mit B - VM und nativ gleich; (3) die Ausnahme eines Threads stirbt erst mit dem Programm (s.o.).
Tests: Konformanz native 5520 (Speicher waechst nicht: 50000 Wuerfe in 12 Mustern), 5521 (Reihenfolge der Destruktoren, Rethrow, `take`, `return`, Zuweisung),
5522 (`resume` mit dem Wert eines Handlers, eines Blocks, eines Aufrufs, einer anderen Methode, einem aeusseren), 5523 (Lambda, Konstruktor, Destruktor, Handler
im Handler, `catch threads`), 5524 (`finally`, `catch` ohne Variable, Ausnahme im Destruktor, tiefer Stapel, nicht gefangen am Ende), vm-life 0150. Doku: [Exceptions](language/14-exceptions.md#exceptions-and-ownership), SPEC 2.1, 2.3 und 7.6, BYTECODE.md "Wichtige Falle".

### Nachtrag 14.12.2026 (7): ein Treiberpaket, das importiert, aber nicht benutzt wird, gibt eine Warnung (E6004)

Entscheidung des Besitzers: "Ein Mittelweg waere zumindest schoen: Wenn ein Geraetetreiber-Paket importiert wird, aber mit keiner seiner Klassen ein
AddDriver aufgerufen wird, geben wir eine Warnung aus." Ein Paket mit `"drivers"` (usb, gpio, i2c, spi) registriert beim Import weiterhin nichts; das
Programm ruft `DeviceManager.AddDriver(new UsbDriver())`. Vergisst es das, findet `DeviceManager.Get("usb:...")` nichts - jetzt sagt es der Compiler:
- `E6004`, eine **Warnung** in lax und strict (der Bau geht weiter), an der `#import`-Zeile, einmal je Paket: "The package 'usb' has device drivers
  (UsbDriver), but the program adds none of them: DeviceManager.AddDriver(new UsbDriver()) - importing a package registers no driver".
- Die Regel ist statisch und sieht das ganze Programm (eigene Dateien, Bibliotheken des Projekts, andere Pakete - nicht das Treiberpaket selbst): keine
  Warnung, sobald irgendwo ein `new` eine Klasse des Pakets oder eine davon abgeleitete macht, oder ein statisches Mitglied einer Klasse des Pakets mit
  ihrem Namen benutzt wird. Damit zaehlen `AddDriver(new UsbDriver())`, ein Treiber in einer Variablen oder einem Feld, eine Methode, die ihn hinzufuegt
  (auch eine, die nicht gerufen wird), eine Unterklasse, eine Bibliothek, die ihn hinzufuegt - und die direkte Benutzung ohne Geraeterahmen
  (`new Gpio.Pin("sim", 1)`, `new I2c.Bus("sim")`, `Gpio.Board.Chips()`), die keinen Treiber braucht. Das geht ueber den Wortlaut hinaus ("mit keiner
  seiner Klassen ein AddDriver"): wer `gpio` direkt benutzt (Konformanz native 3450, 3480, 3490), soll keine Warnung bekommen. Ein Aufruf von `AddDriver`
  mit einem Argument, dessen statischer Typ ein Treiber ist, braucht kein eigenes Kriterium - der Treiber wurde irgendwo mit `new` gemacht; ein Treiber
  aus `Reflect.New` oder einem Native wird nicht gesehen (die Warnung bleibt).
- Nur fuer Programme (eine einzelne Datei, ein Projekt app/console/gui), nicht fuer eine Bibliothek (sie darf das Paket fuer seine Typen importieren
  und die Registrierung dem Programm lassen); nur die `#import`s der eigenen Dateien des Programms - ein Paket, das eine Bibliothek oder ein anderes Paket
  importiert (`circuits` braucht gpio, i2c, spi), ist nicht die Wahl des Programms. `devices` selbst hat keine Treiber eines Pakets (SerialDriver ist der
  Standard).
- Abschalten: es gibt fuer Warnungen des Compilers keinen Schalter (kein Pragma, keine Projekteinstellung) - also keinen fuer diese.
- Wo: forge-c `native/forge/driverwarn.c` (nach der Typpruefung, mit dem Programm, den Quellen und den Manifesten des Stores, die `drivers` des Imports
  liest jetzt auch `linker.c`), in jedem Link eines Programms (einzelne Datei, Projekt, nativ) und in forge serve (`checkProject`, die Fehlerliste von
  spark). Die Zeile des `#import` ist die des Textes nach dem Praeprozessor (`FcCtx.directiveLine`), ein `#include`d-Import nennt seine Datei.
Tests: Konformanz types 3070-3073 (lax, strict, einmal je Paket, Treiber in Methode/Feld/Unterklasse, direkte Benutzung, nur ueber circuits; 2510-2560
zeigen die Warnung jetzt), linkage driver-warning (Projekte: der Treiber in einer anderen Datei, eine Bibliothek, die ihn macht, ein Paket nur ueber eine
Bibliothek, Bibliotheken selbst, forge serve `checkProject`). Doku: [errors](tools/errors.md#device-drivers-that-are-imported-not-added-e6004),
[Devices](devices/README.md#drivers-in-packages-and-the-device-manager-of-spark).

### Nachtrag 14.12.2026 (6): SIGPIPE wird ignoriert

Entscheidung des Besitzers: "Dann lass uns bitte auf SIGPIPE reagieren bzw. eben nicht mehr." Anlass: der Assistent (packages/assistant) laeuft mit
stdout/stderr an den Pipes des spark, der ihn gestartet hat; schloss dieser spark, waehrend andere den Assistenten weiter nutzten, beendete ihn sein
naechstes Schreiben still (SIGPIPE). Ebenso darf spark nicht sterben, wenn er in die Eingabe eines beendeten Kindes schreibt.
- Jedes fire-Programm setzt auf POSIX (Linux, macOS, die BSDs) SIGPIPE beim Start auf `SIG_IGN`: die VM und ein natives Programm in
  `fire_guardInit` (fire_rt.h `fire_pipeSignalIgnore`, auch mit `FIRE_NO_CRASH_HANDLER`; nicht eine Bibliothek - deren Host entscheidet), forge-c in
  `main` (forge serve schon vorher). Windows hat kein SIGPIPE.
- Kinder bekommen den Standard zurueck: packages/process setzt im Kind vor `execvp` `SIG_DFL`, ebenso `fire exec` (vm_exec.c) und die Kinder von
  forge-c (Builder, Testlaeufer, run, Generatoren, Konformanz) - `head`, `git`, `yes | head` verhalten sich wie aus einer Shell.
- Schreiben, dessen Leser weg ist (EPIPE): `print` und die Konsolenausgabe nach stdout/stderr (`IO.Stdio`, `Out()`/`Err()`, packages/console)
  verwerfen den Text still - keine Ausnahme, kein Wiederholen, das Programm laeuft zu seinem eigenen Ende und Exit-Code (VM: vm_pkg.c
  `vmHostStdWrite`, nativ: fire_bridge_io.h `fire_io_consoleWrite`). Schreiben in eine Pipe, einen Socket oder die Eingabe eines Prozesses ueber
  fire-APIs ist der Fehler dieses Schreibens wie jeder andere: `ProcessException` ("The process does not read its input any more."), eine
  `IOException` eines Streams, der Socket meldet sein Ende (`MSG_NOSIGNAL`/`SO_NOSIGPIPE` wie bisher). VM und nativ gleich.
Tests: Konformanz native 5480 (ein Programm druckt in `| head -n 1` und endet mit seinem Exit-Code 7), 5481 (die Eingabe eines beendeten Prozesses:
`ProcessException`), 5482 (ein Kind hat SIGPIPE beim Standard: `yes | head` endet still).

### D19. `undefined!int` bleibt `undefined`

Entscheidung des Benutzers (Dezember 2026): „undefined soll weitergereicht werden, solang das Ziel kein defined Werttyp ist.“ Vorher war
`undefined!int` 0, `undefined!float` 0, `undefined!char` `'\0'`, `undefined!word` 0 und `undefined!string`/`!bool` eine `ArgumentException`.

* `undefined!T` ist für jeden Werttyp `undefined` (`int`, `float`, `char`, `bool`, `string`, `word`, eine Breite, `byte`, mit Einheit, `x!` aus dem
  Kontext) - wie eine Deklaration des Typs `undefined` hält.
* Ein `defined`-Ziel (Variable, Parameter, Feld, Rückgabewert, Element) wirft die `ArgumentException` jeder Zuweisung von `undefined` dorthin.
* Andere Werte werden wie bisher umgewandelt. Für den Typprüfer ist das Ergebnis nur dann nie `undefined`, wenn der Operand es nicht ist
  (TC022 sonst); wo eine Zahl gebraucht wird, sagt `(x ?? 0)!int` welche.

Umgesetzt in fire_rt.h (`coerceType`, `wordOf`; VM und nativ teilen sie), im Typprüfer (`CoercedNull`, die Ableitung von `defined`: `NeedsOf`,
`FieldValueNeeds`), beschrieben in SPEC 3.1 und [Typen](language/02-types.md#converting-).

### D18. Methodenreferenzen: `obj.Method` und `Class.StaticMethod` als Wert

Entscheidung des Benutzers (Dezember 2026), vor allem für Ereignisse (Handler an- und wieder abmelden):

* `obj.Method` und `Class.StaticMethod` ohne Aufruf sind ein Funktionswert wie ein Lambda (speichern, übergeben, aufrufen).
* **Leitregel (Nachtrag):** eine Methode lässt sich in jeder Form referenzieren, in der sie aufgerufen werden kann; ohne die Klammern bekommt man die
  Referenz. Also auch ein nackter Name in der Klasse (`Method`, `StaticMethod`), `this.M`, `obj.child.M`, geerbte Methoden, Methoden eines Interfaces.
* **Statisch über ein Objekt** (`obj.StaticMethod`, ein erlaubter Aufruf): eine Referenz auf die statische Methode; das Objekt wird nicht gebunden;
  sie ist gleich `Class.StaticMethod`.
* **`base.M` als Wert** ist erlaubt: an `this` gebunden, ruft die Implementierung der Basisklasse (nicht virtuell), wie `base.M()`.
* **Überladungen** wählt der Zieltyp (der deklarierte Lambda-Typ der Variable/des Parameters, an die die Referenz geht); mehrdeutig oder ohne Zieltyp:
  Übersetzungsfehler (`TC038`). Die Wahl ist nachvollziehbar: die Referenz ruft **genau die Überladung, die der Compiler gewählt hat** (direkt, nicht
  über die Wahl nach den Werten zur Laufzeit); ist der Zieltyp `any`/ungetypt und `any` ohnehin der Parametertyp, ist die `any`-Überladung richtig -
  dann wird aber auch sie gerufen.
* **Default-Parameter:** hat der Zieltyp weniger Parameter, werden die hinteren Parameter mit Default-Werten mit diesen gefüllt. Eine solche Referenz
  ist eine andere Funktion als die auf die ganze Methode: die beiden sind nicht gleich (bestätigt, Dezember 2026).
* **Generische Methoden:** ihre Typparameter werden aus dem Zieltyp hergeleitet; gelingt das nicht: Übersetzungsfehler.
* **`ref`-Parameter** bleiben ein Übersetzungsfehler (Funktionstypen können `ref` noch nicht ausdrücken; Roadmap: language/roadmap.md 2.2).
* **Ein Feld (eine Property) des Namens gewinnt**: dann ist es keine Methodenreferenz.
* **Keine ungebundenen Instanzmethoden**: `Class.InstanceMethod` als Wert ist ein Übersetzungsfehler (`E4057`).
* **`undefined`:** eine Referenz `obj.M` mit `obj == undefined` wirft schon beim Erzeugen, dieselbe Ausnahme wie der Aufruf `obj.M()` (VM und nativ).
  Ebenso ein schon **zerstörtes** `obj`: die `DestroyedException` beim Erzeugen (`MethodTarget` prüft auch `leafAlive`).
* **Gleichheit**: dieselbe Methode + dasselbe Zielobjekt + dieselben Captures; verglichen wird mit voll qualifizierten Namen (eine Überschreibung, die
  einen Typ anders schreibt - `Geo.Point` statt `Point` -, ist dieselbe Methode).
  Auch die Implementierung einer Interface-Methode mit lockerer getypten Parametern (`Handle(any x)` für `Handle(int x)`, oder umgekehrt) ist dieselbe
  Methode: eine Instanzmethode wird nach der Deklaration verglichen, die sie zuerst überschreibt oder implementiert (die Basisklassen hinauf, dann deren
  Interfaces); eine lockerere Deklaration, die mehrere Überladungen einer Klasse überschreiben (`M(any)` über `M(int)` und `M(string)`), verbindet keine
  davon.
* **Überschreiben nach voll qualifizierten Typen** (auch für gewöhnliche Aufrufe): eine Überschreibung, die einen Parametertyp anders schreibt
  (`Geo.Point` statt `Point`), ist dieselbe Methode und keine weitere Überladung - in der Typprüfung (`OverridesStatic`/`OverloadKey`, der Resolver bei
  doppelten Signaturen: `E4000`), VM und nativ (die Deskriptoren `c:Geo.Point` sind dort schon voll qualifiziert).
* **Nativ, offen:** auf einem fire-Thread mit einem Objekt, das das Hauptprogramm teilt (`globalsCall`), bei Reflection und Aufrufen, die Adressen
  übergeben, wählen nativ die Werte die Überladung (dokumentiert in [Lambdas](language/12-lambdas.md#methods-as-values) und NATIVE_BACKEND.md;
  [Roadmap](language/roadmap.md) 4.2).
* **Zerstörtes Ziel** beim Aufruf: `DestroyedException` (wie ein Lambda mit `on`, SPEC 4.2).
* **Sichtbarkeit** wird an der Stelle der Referenz geprüft (eine private Methode nur dort, wo sie aufgerufen werden könnte).
* **Umgesetzt:** die Typprüfung erkennt die Referenz in `InferMember` und für einen nackten Namen in `InferNameMethodRef` (`InferMethodRef`, der
  Zieltyp kommt über `InferExpected`, auch an überladenen Aufrufen und als Index von `operator[]`), wählt die Überladung (exakte Parametertypen, dann
  ohne gefüllte Defaults, dann nicht generisch; Typparameter per `Bind` aus dem Zieltyp) und legt sie in `FcResolveResult.methodRefs` ab (mit der
  gewählten `FcMethodDecl`, den Typargumenten und dem Ursprung aus voll qualifizierten Typen: eine Instanzmethode nach der Deklaration, die sie zuerst
  überschreibt). Der Compiler macht daraus ein Lambda (`CompileMethodRef`: `(params) => this.M(params)` mit `on` = Ziel, `base.M(params)` mit
  `on` = `this`, bzw. `Class.M(params)`, Parameter getypt wie ein Lambda am Ziel); der Aufruf darin trägt ein bindendes `OverloadHint`
  (`"\x02Name\x1f..."`, die Überladungs-Deskriptoren der gewählten Methode), nach dem die VM (`vmFindMethodEx`) und der native Generator
  (`fgExactFind`) genau diese Überladung der Klasse des Objekts rufen. Der Opcode `MethodTarget` (171) prüft das Objekt beim Erzeugen, `MethodRef`
  (170) setzt `Lam.origin` (`fire_rt.h`: `eq`/`keyHash` vergleichen zwei Referenzen danach und nach dem Ziel). SPEC 4.2.2,
  [Lambdas](language/12-lambdas.md#methods-as-values); Tests `tests/cases/native/4960`-`5092`, `tests/cases/types/2840`-`2844`, `2850`-`2853`.

### D17. „Color Color“: ein Name, der Variable und Typ ist, wie in C#

Gefunden an `UI.Root`/`Window`: eine Property `StartupPosition` vom Enum `StartupPosition` verdeckte im Instanzcode den Typ - `StartupPosition.Default`
war ein Mitglied des Property-Werts, die Pakete schrieben `0!StartupPosition` und eine statische Hilfsmethode. Entscheidung des Benutzers: wie C#
(C#-Spezifikation 12.8.7.2, „Identical simple names and type names“).

* **Regel:** In `E.I` ist `E` eine lokale Variable, ein Parameter, ein Feld oder eine Property, **deren geschriebener Typ der Typ namens `E` ist**
  (derselbe Typ nach der Auflösung der Namensräume). Dann gelten beide Bedeutungen, und `I` entscheidet: ein Mitglied des Typs (ein Enum-Wert,
  `Name`/`Parse`/`IsDefined`/`Values` des Enums, ein statisches Feld, eine statische Property oder Methode der Klasse oder ihrer Basis, ein Typ darin
  `E.T.I`) macht `E` zum Typ, alles andere zur Variable.
* **Bedingung wie in C#:** nur der gleiche Typ. Ein Mitglied eines anderen Typs (`Shade Color` neben der Klasse `Color`) bleibt das Mitglied, es gibt
  keinen Rückfall auf den Typ. Arrays, generische Typen, Zeiger und Lambda-Typen nehmen nicht teil.
* **`var` wie in C#, soweit der Typ bestimmbar ist** (Entscheidung des Benutzers): der Resolver leitet den Typ des Initialisierers leicht ab, wo er an
  der Deklaration feststeht - `new T(...)`, ein Cast `x!T`, ein Enum-Wert, eine Variable/ein Feld/eine Property mit bekanntem Typ, ein Aufruf einer
  Methode mit geschriebenem Rückgabetyp und ein Mitglied davon (`InitializerTypeName`; die Referenzen des schon aufgelösten Initialisierers sagen,
  was statisch und was ein Enum-Wert ist). Sonst (Bedingung, Operator, Index, generische Methode, Lambda) bleibt die `var`-Variable die Variable.
  Verworfen: die Entscheidung über `E.I` bei `var`-Wurzeln in die Typprüfung zu verschieben - die Referenzen für den Bytecode entstehen im Resolver,
  das hätte eine zweite Auflösung nach der Typprüfung gebraucht.
* **Eindeutig**, weil fire statische und Instanzmitglieder gleichen Namens in einer Klasse verbietet (`E4076`).
* **Umgesetzt:** der Resolver entscheidet (`native/forge/resolver.c`: `ColorColorRoot`, `ColorColorKeeps`) und hinterlässt die Wahl in den Referenzen,
  die der Bytecode-Compiler liest (VM und nativer Generator folgen, er erzeugt C aus dem Bytecode); die Typprüfung liest die als Typ gelesenen Wurzeln
  (`FcResolveResult.colorColor`, `IsColorColorRoot`), die Vervollständigung von spark bietet nach `Color.` beides an (`svColorColor`). SPEC 4.1.1;
  Tests `tests/cases/types/2820`-`2825`, `tests/cases/native/4940`. Die Umgehungen in `packages/windows` und `packages/ui` sind entfernt.

### D16. `replace this.f = v`: der alte Wert geht, wenn er dem Objekt gehört (D1)

Eine Zuweisung an ein Feld zerstört den alten Wert nicht (D1): sonst müsste fire bei jeder Zuweisung ausschließen, dass noch jemand auf den alten
Wert oder seine Kinder zeigt, und Zerstören soll nie stillschweigend geschehen. Entwurf des Benutzers: das neue Schlüsselwort **`replace`** sagt es
ausdrücklich.

* **Form:** `replace <Feld> = <Wert>` als Anweisung. Ziel: ein Feld (`this.f`, `f` in einer Klasse, `obj.f`, eine Property) oder ein statisches
  Feld (`Class.f`, Besitzer ist das Programm, der globale Scope). Nicht für Variablen (`E4080`): ihre Werte gehören ihrem Scope und gehen mit ihm;
  wer früher aufräumen will, schreibt `delete x` und dann die Zuweisung. Nicht für Elemente, Zeiger, `+=` (Parserfehler `E3165`/`E3166`).
* **Was geht:** der alte Wert, wenn er ein Objekt, Array, Puffer oder Lambda ist, das der Halter **direkt besitzt** (`alt is from obj`, beim
  statischen Feld `is from global`) und das Feld ihn nicht wieder hält (`replace this.f = this.f`). Zerstört wie mit `delete` (Destruktor, was es
  besitzt, geht mit - ein `Dictionary` samt Inhalt).
* **Was bleibt:** ein Wert, der dem Halter nicht gehört - eine Referenz auf Fremdes, ein Wert, den der neue Ausdruck mit `take` herausgenommen
  hat -, `undefined`, Werttypen: nur überschrieben, **kein Fehler**. Begründung: `delete` zerstört alles, was man ihm gibt (es prüft keinen
  Besitz); `replace` ist dagegen das Aufräumen des Objekts in seinen eigenen Feldern. Ein Feld hält mal Eigenes, mal eine Referenz (ein Elternteil,
  ein geteilter Cache) - ein Fehler bei der Referenz machte `replace` für solche Felder unbrauchbar, und Zerstören von Fremdem wäre genau das
  stille Zerstören, das D1 vermeiden will.
* **Reihenfolge:** alten Wert lesen, neuen Wert auswerten, speichern (mit dem Besitz von `=`: Frisches gehört dem Objekt, `take` verschiebt),
  **dann** den alten zerstören. Abweichend vom ersten Vorschlag (erst löschen, dann speichern): so zeigt das Feld nie auf einen zerstörten Wert -
  der Destruktor des alten sieht schon den neuen, eine Ausnahme im Destruktor lässt das Feld mit dem neuen Wert zurück, und die Debug-Warnung für
  hängende Referenzen (DanglingWatch) sieht im Feld keinen toten Wert. `replace this.f = Make(this.f)` liest den alten Wert, weil der neue zuerst
  ausgewertet wird; der Besitz wird erst nach der Auswertung geprüft, also bleibt ein mit `take this.f` herausgenommener Wert am Leben.
* **Andere Referenzen** auf den alten Wert prüft `replace` nicht (wie `delete`): sie bekommen die DestroyedException.
* `replace` ist ein Schlüsselwort (kein Name mehr; der Parameter `replace` in circuits.ui heißt jetzt `replacement`), im Editor hervorgehoben.
* Umgesetzt: Lexer/TokenType.Replace, Parser.ParseReplace (AssignExpr.Replace), Resolver (E4080), Compiler.CompileReplace, OpCode.ReplaceOld
  (VM.cs, CppGenerator.cs: `isFrom`/`isFromGlobal`, `sameRef`, `deleteValue`). Tests: SyntaxTests, TypeTests, native Fälle 4405-4407.
  Doku: 13-ownership "replace", 01-basics "Keywords", SPEC 2.5.

### D1. Zerstört eine Feldzuweisung den alten Wert, wenn er dem Objekt gehört?

**Entschieden (D16): nein - `=` zerstört nie; wer den alten Wert loswerden will, schreibt `replace`.**

`this.d = new Dictionary<string, Node>()` ein zweites Mal: das alte Wörterbuch samt Inhalt lebt weiter, bis der Besitzer (das Objekt) endet.
Das gilt für jedes Objekt in einem Feld, nicht nur für Wörterbücher. Gefunden in Raser: ein Nachbau wuchs in sechs Runden von 142 auf 846 MB.

* Dafür: kein stilles Wachsen, wenn ein Feld immer wieder neu belegt wird.
* Dagegen (Tendenz des Benutzers: **nicht automatisch zerstören**): auf den alten Wert kann noch jemand zeigen - ein Kind oder Kindeskind des
  Objekts, ein Lambda, das ihn mitgenommen hat, ein Thread, dem er mit `handover` übergeben wurde. Das müsste vor dem Zerstören ausgeschlossen
  werden; sonst läuft diese Referenz später in eine DestroyedException. Die Container (D3) zerstören nur als Komfort, und nur, was ihnen
  ausdrücklich mit Besitz übergeben wurde.
* Heute: `delete this.d` vor der neuen Zuweisung. Möglich wäre stattdessen ein Hinweis des Typprüfers, wenn ein Feld, das ein eigenes Objekt hält,
  ohne `delete` neu belegt wird.

### D15. `x!` zu einem String bleibt ein Fehler

`a! + s` mit einem String-Anker, `5!string` und `x!` neben einem bool werfen weiter (`Cannot coerce type Int to String: '!' does not make the text of
a value (write "" + x or x.ToString()).`), und wo die Typen bekannt sind, ist es zur Übersetzungszeit `TC013` (auch lax, auch für `5!string`).
Entscheidung des Benutzers: `!` macht keinen Text; der Text eines Werts ist `"" + x` oder `x.ToString()` (D14). SPEC 3.1, 02-types.md
"Converting", 05-units.md.

### D14. Eine Deklaration `string` hält einen String: was hineingeht, wird sein Text (`x.ToString()`)

Gefunden bei `string k = Color.Blue`: `k is of string` war False. Das galt für jeden Wert und jede Stelle - `string j = 5`, ein `string`-Feld,
-Parameter, eine `string`-Rückgabe hielten die Zahl 5 (`j.Length` war `Field access on a value of type Int which is not an object.`), weil die
Laufzeit eine `string`-Deklaration nicht umwandelte und nicht prüfte (nur `defined string` und `string s[]`, dort mit einer ArgumentException).
Entscheidung des Benutzers: **umwandeln, wie die Doku sagt.**

* Ein Wert, der dorthin geht, wo `string` deklariert ist - Variable, Feld, statisches Feld, Parameter, Rückgabe, Property, Element von `string a[]`,
  ein `T` mit dem Typargument `string` (`List<string>`) - wird `x.ToString()`, in VM und nativ, Debug und Release. `undefined` bleibt undefined
  (`defined string`: die ArgumentException wie bisher; erst wird umgewandelt, dann undefined geprüft).
* **Jede Klasse hat `ToString()`** und darf es überschreiben; ohne eigenes gibt es `<object Name>` (auch ein Record). Jeder Wert außer undefined
  hat `ToString()` - vorher fehlte es für int, float, bool, Arrays, Objekte ohne eigenes (`MissingMemberException`; der Typprüfer meldete TC008).
  `x.ToString()` und `"" + x` geben denselben Text: Zahl mit Einheit (`5m`), `True`/`False`, das Zeichen, der Name des Enum-Members, `<array>`,
  `<object Name>`. Ausnahme: ein Byte-Puffer - `buffer.ToString()` dekodiert seine Bytes (so war es schon), `"" + buffer` ist `<buffer n bytes>`;
  eine `string`-Deklaration nimmt den Text von `ToString()` (offen, ob `"" + buffer` folgen soll).
* Ein Objekt mit eigenem `ToString()`: es läuft an der Stelle der Deklaration (VM: `StringifyForText`, verschachtelt; nativ: `toStringValue` ->
  `userToString`). Wirft es, läuft die Ausnahme von dort weiter, die Deklaration behält, was sie hatte. Ein `ToString()`, das selbst in
  `string`-Deklarationen speichert, geht (getestet).
* **Kosten:** wo der Typprüfer weiß, dass ein String hineingeht, wird nichts übersetzt (lokale Variablen, globale, Rückgaben: GuardTop nur für
  Werte, die nicht sicher ein String sind). Ein `string`-Parameter, dem jeder Aufruf des Programms einen String gibt, bekommt keine Prüfung im
  Prolog (TypeChecker: DerivedStrings, hergeleitet wie `defined`, mit denselben Bedingungen - nicht für Pakete, Module, Reflection, Namen in
  Strings). Sonst bleibt eine Prüfung der Art (`kind == String || kind == Undefined`, ein Vergleich) am Parameter und am Feld, wie bei
  `int`-Feldern und -Parametern; umgewandelt wird nur, was kein String ist. Nativ bleibt ein `string`-Parameter eine gezählte Variable (wie zuvor).
* **Typprüfer:** die Deklaration hält danach einen String (der statische Typ ist `string`). Ein Wert, der sicher kein String ist (Zahl, bool, Enum,
  Objekt), in eine `string`-Deklaration ist im **strict**-Modus die Warnung **`TC034`** (nie ein Fehler; lax nichts). Begründung: die Umwandlung
  ist Regel der Sprache und vorhandener Code gibt Zahlen in `string`-Parameter; TC001/TC002/TC003 wären im strict-Modus Fehler und würden ihn
  brechen. `string j = 5; j == 5` ist jetzt False.
* **Nachtrag (24.11.2026, vom Benutzer beauftragt):** eine Zahl, ein `char` oder ein `bool` an einem **Parameter** `string` (Argument, Indexer,
  Operator, Setter, typisiertes Lambda, Default-Wert) ist die Warnung **`TC037`**, in lax und strict (dort statt `TC034`). Ein Name oder Schlüssel
  als Zahl ist dort meist ein Versehen (`row[0]` am früheren `operator[](string name)` von `Data.Row`). Zuweisungen an Variablen, Felder und Elemente
  bleiben ohne Warnung in lax (die Deklaration `string` steht für die Umwandlung; strict: `TC034`). Die Umwandlung selbst bleibt.
* Umgesetzt: DeclaredKind.StringKind / OfStore (die Art einer `string`-Deklaration, nie mit NonNullBit), VM.GuardDeclared, VM.DeclaredText,
  ArrayElem.IsStringText, DeclaredType.WantsString, Compiler.EmitLocalGuard, TypeChecker.GuardLocalValue/GuardValue/NoteCall (DerivedStrings),
  fire_rt.h guardStr/guardStrSlot, CppGenerator.GuardStmt/GuardKindCall/ClassGuard. Tests: TypeTests (VM Debug/Release, TC034), nativer Fall 1656.

### D13. `x!`, `x:`, `x:!` haben einen statischen Typ, die Umwandlung steht zur Übersetzungszeit fest

Vorher kannte nur der Compiler die Ankerregel (SPEC 3.2) und entschied zur Laufzeit; der Typprüfer hielt `b + a:!` für unbekannt (`var c = b + a:!`
war TC019), ein bloßes `!` wirkte nur neben einem Anker (`int i = 2.6!` war die ArgumentException), und `F(a:!)` war ein Syntaxfehler.
Entscheidung des Benutzers:

* Der Typprüfer spiegelt die Ankerregel (TypeChecker.InferOperands): genau ein Operand fragt - er bekommt Art und Einheit des Ankers; beide fragen -
  unitless, die Typen bleiben; ohne Kontext bleibt der Typ, die Einheit wird unitless.
* Wo Art und Einheit des Ankers statisch bekannt sind, übersetzt der Compiler die feste Umwandlung (ResolveResult.FixedCoercions); sonst bleibt der
  Laufzeitweg. Die Ergebnisse sind dieselben (die Tests übersetzen jeden Fall auf beide Arten, VM und nativ, Debug und Release).
* Der Kontext einer Deklaration zählt: `int i = 2.6!` (3, gerundet wie `!int`), `float:km d = a:!`, ein typisierter Parameter, ein typisiertes
  Feld, eine typisierte Rückgabe. `string`, `bool`, Klassen und `any` sind kein Kontext.
* Der statische Typ ist nie genauer als die Laufzeit: neben `any` ist das Ergebnis `any`; eine ganze Zahl, die `:` aus ihrer Dimension nimmt
  (`5mm:unitless` ist 0.005, `2km:unitless` ist 2000), ist "int oder float". Dabei fiel auf, dass `int c = a:unitless` bisher einen float in der
  `int`-Variablen hielt (der Prüfer hielt das Ergebnis für int und ließ die Laufzeitprüfung weg) - jetzt die ArgumentException
  `Variable 'c' is an int, not Float.`
* `:` zum Anker scheitert nie (eine andere Dimension rechnet in die Basiseinheit, `500m: + 2kg` ist `502kg`), also gibt es dafür keinen
  Übersetzungsfehler; eine ganze Zahl in die gröbere Einheit des Ankers ist TC007. Was immer scheitert - `x!` neben einem String oder bool - ist TC013.
* Geändert im Fehlerfall: `a! + u` mit undefiniertem `u` meldet jetzt den undefinierten Operanden der Rechnung (`Type Undefined is not numeric.`)
  statt des undefinierten Ankers; `a! == u` meldet weiter den Anker.
* Parser: `F(a:)`, `F(a:!)`, `F(a:, b)`, `F(a:!int)`, `F(a:! + b)` sind Umwandlungen; `F(size: 2)`, `F(flag: !x)` und `F(a: -b)` bleiben benannte
  Argumente (nach dem Doppelpunkt steht dort ein Wert). Entscheidung des Benutzers zu `F(a: -b)`: benannt ist `name:` nur **am Anfang eines
  Arguments** (`F(a: -b)`, `F(x, a: - b)`); sonst gilt das übliche Parsen - `F(1 + a: - b)`, `F(g(a:) - b)`, `F((a: - b))` sind Ausdrücke mit der
  Umwandlung `a:` (TypeTests "Parser: nur am Anfang eines Arguments", 03-operators.md, 05-units.md).

### D12. `defined` wird im Debug-Build hergeleitet wie im Release-Build

Bisher leitete ein Debug-Build nichts her (die Begründung: der Debugger ruft Methoden mit dem auf, was man ihm gibt). Dadurch hatte
`[InferDefined]` dort keine Wirkung, `Reflect.Set(c, "count", undefined)` speicherte im Debug-Build das undefined und warf im Release-Build,
und ein Feld ohne Initialisierer begann einmal bei undefined und einmal bei 0. Entscheidung des Benutzers: beim Entwickeln sieht man dasselbe
Verhalten wie im Release-Build - dieselben Prüfungen, Meldungen und Anfangswerte, in VM und nativ. Der Debugger schreibt mit `set` nur Werte der
Art, die die Variable hält (nie undefined). Ausgenommen bleiben Plugins und Module. Linker.CompileAndLink (TypeChecker.DeriveDefinedOverride).

### D11. Ein Methodenname ist statisch oder für Instanzen, nicht beides

Gefunden von einem Agenten: `static bool Inside(R a, R b)` neben `bool Inside(int x, int y)` in einer Klasse. Als Programm meldete der Compiler
`E4057` für `R.Inside(a, a)`, obwohl die statische Überladung passte; im Paket `ui` kam beim Übersetzen nichts und erst zur Laufzeit eine
ArgumentException ("not a static method"). Entscheidung des Benutzers: verboten, schon bei der Deklaration - `E4076` im Resolver, für eine Klasse
und über ihre Basisklassen, auch in Paketen (das Paket wird dann nicht gebaut). SPEC 5.4.3, Resolver.ValidateStaticAndInstance.
**Die Regel gilt für jeden Member mit Namen** (der Benutzer: "statisch und Instanz desselben Namens dürfen nicht gemischt werden"): Methoden, Felder
und Properties, auch über Kreuz - `static int n` neben `int n` (übersetzte bisher, `A.n` scheiterte zur Laufzeit mit "has no static field"), eine
statische Property neben einer Instanz-Property (bisher `E5000 Internal error: method 'get_Size' ... registered twice`) oder neben einer
Instanz-Methode, eine statische Methode neben einem Instanz-Feld - in einer Klasse und über die Basisklassen. Kein Standardpaket mischte sie.
Dazu `E4077`: ein Feld oder eine Property ist in einer Klasse einmal deklariert (zwei Properties, zwei Felder oder Feld und Property desselben
Namens; bisher E5000 bzw. still die letzte Deklaration). Erlaubt bleiben ein Feld der Basisklasse, das die abgeleitete noch einmal deklariert, und
eine Methode neben einem Feld oder einer Property desselben Namens (beide statisch oder beide für Instanzen).

### D9. `print` eines zerstörten Objekts ist die DestroyedException

`print(x)`, `"" + x` und `$"{x}"` mit einem zerstörten Objekt werfen die DestroyedException, wie jede andere Verwendung - in VM und nativ, mit und
ohne `ToString()`. Vorher schrieb die VM für eine Klasse ohne `ToString()` `<object P>`, und nativ las `print` freigegebenen Speicher (dann
`<object>`). Ein lebendes Objekt ohne `ToString()` zeigt weiter `<object P>`. VM.StringifyForText, fire_rt.h pieceOf.

### D10. Eine Deklaration `Bag<int> b` prüft die Typargumente

Ein Parameter, ein Feld, eine Rückgabe oder eine Variable, die mit einer generischen Klasse und Typargumenten deklariert ist, nimmt nur ein Objekt
mit diesen Typargumenten: `Parameter 'b' is a Bag<int>, not Bag<string>.` (eine ArgumentException, in VM und nativ gleich). Vorher prüfte die
Deklaration nur die Klasse; die VM rechnete mit dem falschen Wert weiter, nativ kam die Meldung erst am Ergebnis. Durch gehen weiterhin: ein Objekt
ohne bekannte Typargumente (`new Bag()`), eine abgeleitete Klasse, die der Basisklasse diese Typargumente gibt (`class IntBag : Bag<int>`), und
Stellen, an denen das Typargument der Deklaration nicht bekannt ist (`Bag<any>`). In generischem Code zählt das Typargument des Objekts
(`Bag<T> other` in `Bag<int>`: ein `Bag<int>`).
**Kovarianz** (Entscheidung des Benutzers: was von Animal abstammt, ist als Animal zuweisbar und nutzbar): ein `List<Dog>` geht dorthin, wo
`List<Animal>` oder `List<INamed>` deklariert ist, ein Dog-Array dorthin, wo `Animal a[]` steht. Das Objekt bzw. das Array **behält seinen Typ** und
prüft weiter, was hineinkommt: `animals.Add(cat)` auf einem `List<Dog>` und `all[0] = cat` auf einem Dog-Array sind die ArgumentException
(`Parameter 'value' is a T (Dog), not Cat.`). Die Gegenrichtung (`List<Animal>` in `List<Dog>`) und fremde Klassen gehen nicht. Das ersetzt die
frühere Regel, dass ein Array einer abgeleiteten Klasse nicht in die Deklaration der Basisklasse geht.
**`new Dog[n]` ist von Anfang an ein Dog-Array** (Klasse, Interface, Record, `string`, Enum; Compiler: TypeArray nach NewArray): vorher war es
untypisiert, bis eine Deklaration es typisierte - `any d = new Dog[2]; Cat c[] = d` ging durch und machte es zum Cat-Array. Ein Zahlen-Array
(`new int[n]`) bleibt offen, bis eine Deklaration ihm Breite und Einheit gibt - **es merkt sich aber seine Art** (int, float, bool, char;
ScriptArray.OpenKind, nativ Arr.open, im Bytecode TypeArray mit ArrayElem.OpenFlag nach NewArray): `new int[n]` geht dorthin, wo ints jeder
Breite und Einheit deklariert sind (`int[8] a[]`, `int:cm a[]`), und in eine float-Deklaration (eine ganze Zahl geht in einen float, wie bei
Werten und Literalen; die Doku verbietet `float f[] = new int[2]` nicht), nicht in eine Klasse, einen String, bool oder char;
`new float[n]` nicht in `int a[]` (`An array of int cannot be stored where an array of Cat is declared.`, TC001 wo beide Typen bekannt sind).
Vorher ging `any d = new int[2]; Cat c[] = d` durch und machte das Array zum Cat-Array. Was in ein noch offenes Array gespeichert wird, ist
weiter ungeprüft; ein Literal (`[1, 2]`) merkt sich nichts. Nativ kostet das Merkmal ein Byte im Array-Kopf (auf 64 Bit im Füllbereich, auf
32-Bit-Zielen 8 Byte je Array).
**Ein Array als Rückgabetyp wird geprüft** wie die Zuweisung an eine Array-Variable dieses Typs (Compiler: TypeArray vor Return): `Cat[] F(any a)
{ return a }` gab ein Dog-Array zurück, `int[] F(any a)` sogar einen String. Der Typprüfer meldet ein Array der Basisklasse in der Deklaration
der abgeleiteten (`Dog d[] = animals`) als TC001 (ein einzelnes Objekt darf weiter die abgeleitete Klasse sein).
DeclaredType.WithTypeArgs / TypeArgsFit, VM.ClassArrayIsOf, nativ ClassGuard mit `guardTypeArgsFailed`, `TArg.isA` / `ArrClass.isA` mit `typeNameIn`.
**Nachtrag Dezember 2026: jedes `new T[n]` ist geschlossen** (`new int[n]`, `new float[n]`, `new bool[n]`, `new char[n]`, `new int[n][m]`; Entscheidung des Besitzers): "ein noch offenes Array nimmt
alles" gilt nicht mehr, an keiner Stelle - `any a = new int[n]`, Argument, Rueckgabe, Feld, Element eines anderen Arrays. Das Array ist ein int-Array (float, bool, char entsprechend; ohne Einheit,
wie das von `var a = new int[n]`), `a[i] = "x"` ist die ArgumentException eines typisierten Arrays, VM und nativ gleich; wo der Typ des Arrays dem Typpruefer bekannt ist, ist es TC001 an der
Zuweisung (Warnung im lax-Modus, Fehler im strict-Modus: unveraendert). Die *Variable* `any` bleibt frei: sie darf spaeter ein anderes Array (`[1, "zwei"]`, `new any[n]`, `new float[n]`) oder einen
anderen Wert halten. Offen bleiben nur Breite und Einheit: `Arr.open` (VM wie nativ) heisst nur noch "eine Deklaration darf dem Array einmal ihre Breite und Einheit geben" (`int[8] b[] = a`,
`float:m c[] = a`, `arrRetypeOpen`), die Art-Regel (`arrOpenFits`) ist die alte. Das Array entsteht von Anfang an gepackt (nativ `newTypedArrayOpen`).
**Nachtrag 13.12.2026: ein Array behaelt seinen Elementtyp, eine Deklaration typisiert es nicht um** (Entscheidung des Besitzers: "int bleibt int und int[8] bleibt int[8]"). Die einmalige Umtypisierung, die eine
Deklaration an einem Array von `new int[n]` vornahm (`int[8] w[] = new int[2]`, `float:m c[] = o`, `float f[] = new int[2]`), ist entfernt: ein Array, das schon einen Elementtyp hat (`new int[n]`, ein getypter
Parameter, Feld oder Variable, eine Kopie), geht nur dorthin, wo genau dieser Elementtyp deklariert ist - gleiche Art, Breite und Einheit; sonst ist es die `ArgumentException` "An array of int cannot be stored where an
array of int[8] is declared." (VM und nativ gleich), und wo der Typpruefer beide Typen kennt, der Fehler `E4088` (immer ein Fehler, lax wie strict). Nur ein **Literal** (`[1, 2]`, `[300, 2]`, offene Arrays von `any`)
hat keinen eigenen Elementtyp und wird von der Deklaration typisiert, die es aufnimmt. Weg ist damit der ganze Zustand "offen": `Arr.open`, `arrOpenFits`, `arrRetypeOpen`, `arrOpenTyped`, `newTypedArrayOpen`, im Bytecode
das Merkmal `AE_OpenFlag` (0x80) von `TypeArray` und die Pruefungen in VM und Laufzeit. Ein Array einer Breite, Einheit oder von floats entsteht ueber die Deklaration mit Groesse (`int[8] a[n]`, `float:m c[3]`);
`new int[n]` ist ein Array des `int` des Programms. Test 2224 (er verlangte die Umtypisierung) behauptet jetzt die neue Regel; neu 5353 (Laufzeit), types/3020 (E4088).
**`foreach` ueber eine Unterklasse von `List`, die `operator[]` ueberschreibt, ruft die Ueberschreibung** (wie `list[i]`): der schnelle Enumerator (liest das Array hinter der Liste) gilt nur, wenn die
Klasse des Objekts genau `List` ist (`__EnvCall(14, ...)`), sonst liest der Enumerator durch die Liste.

**Nachtrag 13.12.2026: ein bekannter Typfehler ist ein Fehler, lax wie strict** (Entscheidung des Besitzers). Ein Wert, dessen Typ der Typpruefer kennt und der nicht passt, ist kein Warnung-in-lax mehr:
`TC001` (Zuweisung, Initialisierer, Feld, Eigenschaft, Array-Element), `TC002` (Argument; auch der Parameter einer Lambda: "Parameter 'x' of the lambda is of type ... but the lambda is called with ...") und `TC003`
(Rueckgabe) melden `int n = "x"`, `int k = 2.5`, `f("zwei")`, `a[0] = "x"` fuer ein `int[]`, `bool b = 3`, einen Enum-Wert in `int` und umgekehrt (`c!int`, `n!Color`) als Fehler. Was lax schon still umwandelt
(`int` in `float`, ein Wert in `string` mit `TC034`/`TC037`) bleibt, es kommt keine Umwandlung hinzu und keine fort. Die Geschwister "der Typ ist nicht bekannt" (`any`, `class`, Element einer rohen `List`, Aufruf
auf `any`: "Cannot assign a value whose type is not known here ('any') ... write 'x!T'") bleiben wie sie waren: lax Warnung, strict Fehler; die Laufzeit prueft in beiden. Nicht geaendert: "A condition must be a
'bool'", Bereichsgrenzen, `TC006` (Einheit) und die Zahl der Typargumente - weiter lax-Warnungen (offene Frage im ROADMAP-Abschnitt 25). Fallout: kein Paket, keine App, kein Beispiel des Repositorys traf die neue
Regel (Pakete in zwei Durchgaengen, alle 41 Projekte, spark, Samples: 0 Fehler); getroffen wurden nur Tests, die absichtlich falsch typisieren (rund 64 Faelle, 146 Stellen): sie leiten den falschen Wert jetzt
ueber `any` (die Laufzeitpruefung wird weiter getestet), die erwarteten Diagnosen der `types`-Faelle sind Fehler statt Warnungen. Der Grafik-Aufruf `new Framebuffer(w, h, ColorMode.Palette)` (die Parameter
sind `int`, die Werte Enums) brauchte danach `ColorMode.Palette!int`; seit dem Nachtrag vom 14.12.2026 zu D8 (Ueberladung nach Enum-Typ) hat die Grafik-API zu jeder int-Form eine Enum-Ueberladung desselben Namens. `class` bleibt "jedes Objekt, keine Zahl, kein Text, kein Array, keine Lambda": eine Zahl in `class` ist ein bekannter Fehler.

### D8. Eine Deklaration `Color c` prüft zur Laufzeit

Ein Parameter, ein Feld, eine Property, eine Rückgabe oder eine Variable, die mit einem Enum deklariert ist, nimmt einen Wert dieses Enums oder
undefined - alles andere ist eine ArgumentException (`Parameter 'c' is a Color, not Int.`), wie bei `Dog d` für Klassen. Vorher prüfte das nur
der Typprüfer (und zur Laufzeit `defined Color c`, `Color cs[]` und ein `T` mit dem Typargument `Color`). Eine Zahl geht mit einem Cast hinein
(`5!Color`); ein Enum-Wert geht weiter ohne Cast in ein `int` - und ist dort seine Zahl (`int n = Color.Blue`: `print(n)` gibt `2`, `n is of int`
stimmt; vorher blieb der Wert in einer `int`-Deklaration ohne `defined` ein Enum-Wert, in VM und nativ, und in `int a[]` nur in der VM;
DeclaredKind.Accept, fire_rt.h guardKind). Entscheidung des Benutzers. Compiler.DeclaredTypeOf, TypeChecker.GuardLocalValue /
GuardValue (SPEC 8.10b).

**Nachtrag 14.12.2026: ein Enum ist auch fuer die Ueberladung ein eigener Typ** (Entscheidung des Besitzers: "That behaviour is obsolete, since enums are no
longer treated like ints. Overloading must be allowed from now on and matched properly."). Bisher war ein Enum-Parameter fuer die Ueberladung ein `int`-Parameter
(Deskriptor `k:int`): `F(int)` neben `F(ColorMode)` endete im irrefuehrenden `E5000: Internal error: method 'F' ... was registered twice`, und mit anderer
Stelligkeit (`F(int a, int m = 0, int key = -1)` neben `F(int a, ColorMode m)`) waehlte `F(1, 1)` die Enum-Ueberladung und warf zur Laufzeit. Jetzt hat jedes Enum
seinen eigenen Deskriptor (`e:<voller Name>`, Compiler OverloadTypeOf, Typpruefer OverloadDescriptor/StaticScore/Assumptions, VM vmScore, nativ
OverloadScoreExpr/HintHolds). Regeln (SPEC 5.4.3): ein Enum-Wert passt genau auf einen Parameter seines Enums (wie ein exakter Grundtyp); ein `int` passt auf
keinen Enum-Parameter (keine implizite Umwandlung, wie `TC001`/`TC002` es fuer Zuweisungen sagt); `M(Color)` neben `M(Shade)` und neben `M(int)` sind
Ueberladungen, dasselbe Enum zweimal (auch `Side`/`Geo.Side`) ist der Deklarationsfehler `E4000`, fuer Konstruktoren ebenso. Wo der Typpruefer den Typ kennt,
waehlt er; ist er unbekannt (`any`), waehlen die Werte zur Laufzeit wie fuer jede Ueberladung: ein Enum-Wert die Ueberladung seines Enums; gibt es keine, geht er
- wie bisher bei einer einzelnen Methode (D8) - in einen `int`-Parameter und ist dort seine Zahl, bewertet knapp unter dem exakten Typ (960, ueber `int`->`word`
950 und `int`->`float` 900). Eine Methodenreferenz waehlt nach dem Zieltyp (`lambda<ColorMode>` die Enum-, `lambda<int>` die int-Ueberladung, SPEC 4.2.2).
Die Grafik-API bekam ihre Enum-Formen als Ueberladungen der alten Namen (`new Framebuffer(w, h, ColorMode.Palette)`, `FromImage`/`FromResource`/`FromFile`/
`FromPixels(..., ColorMode.X)`, `Blit`/`BlitRegion`/`BlitScaled(..., BlitMode.X)`, `new Pen(c, w, PenShape.Square)`, `new ToolPath(PathKind.X, ...)`,
`new Slicer(w, px, FillStrategy.X)`); die Ersatznamen vom 14.12. (`Framebuffer.Create`, `...As`, `Pen.Create`, `ToolPath.Create`, `Slicer.Fill`) sind wieder
entfernt (nie veroeffentlicht). Programme, die vorher uebersetzten, aendern ihr Verhalten nur dort, wo eine Zahl bisher eine Enum-Ueberladung waehlte (und deren
Parameterpruefung warf): sie waehlt jetzt die Ueberladung, die die Zahl nimmt (`int`, `any`, ...).

**Nachtrag 14.12.2026 (2): passt keine Ueberladung, ist das `TC002`** (Entscheidung des Besitzers, Folge von "ein bekannter Typfehler ist ein Fehler",
13.12.2026). Bisher uebersetzte `G.H(1)` mit nur `H(ColorMode)` und `H(Shade)` oder `I(true)` mit `I(int)`/`I(string)` und warf erst zur Laufzeit die
`ArgumentException`. Jetzt: kennt der Typpruefer den statischen Typ jedes Arguments und nimmt keine Ueberladung passender Stelligkeit (Vorgaben ergaenzt) sie
nach denselben Punkten wie die Laufzeit (StaticScore = vmScore/OverloadScoreExpr), ist der Aufruf der Fehler `TC002`, in lax wie strict ("No overload of 'H'
of 'G' takes (int) - the candidates are H(ColorMode), H(Shade)"; Konstruktoren "No constructor of 'P' takes ..."). Gilt fuer statische und Instanzmethoden,
den Namen ohne `this.` in der Klasse, `base.`, `new`, Aufrufe ueber ein Interface und Methoden einer Basistyp-Erweiterung (`class extends string`, ab zwei
gleichnamigen). Kein Urteil (wie bisher Laufzeitwahl; lax Warnung / strict Fehler nur, wo es das schon gab): ein Argument `any` oder sonst unbekannten Typs,
ein Argument, dessen Klasse Basisklasse oder Interface einer Parameterklasse ist (TC_Unknown: das Objekt kann eine sein), ein Parameter vom Typparameter
(Methode oder Klasse), ein virtueller Aufruf, wenn eine bekannte Unterklasse (oder ein Implementierer des Interfaces) eine Methode des Namens hat, die die
Argumente nehmen kann, ein Empfaenger mit unbekannter Basis, benannte Argumente; im Ausdrucksbaum bleibt es vom Modus. Eine Methodenreferenz ohne passende
Ueberladung war schon `TC038`. Typpruefer: typechecker3.c NoOverloadFits/SubtypeMayTake/ExtensionNoOverloadFits. Konformanz types 3032/3033, native 5392
(der Weg ueber `any` bleibt die `ArgumentException`, VM und nativ gleich). Im Repo-Code fand sich kein solcher Aufruf.

**Nachtrag 14.12.2026 (3): Operatoren und die einzelne Erweiterungsmethode** (Entscheidung des Besitzers: "We still have to check the operator
overloads. At that point we can also tackle 1)."). Offen geblieben waren aus (2): eine Methode einer Basistyp-Erweiterung, die als einzige ihres Namens
passt (`"a".Y("s")` mit nur `Y(int n)` uebersetzte und warf zur Laufzeit), und die Operatoren einer Klasse. Jetzt:
- Die einzelne Erweiterungsmethode bekommt die Argumentpruefung jedes Aufrufs (die Meldungen von CheckAssignable: Klasse, Array, andere Art, TC037)
  fuer die Argumente bekannten Typs: `TC002` "Cannot assign a value of type 'string' to parameter 'n' of 'Y' of type 'int'", lax wie strict; eine Zahl
  in einen `string`-Parameter ist `TC037` (Warnung). `any`/unbekannt, ein Lambda, ein Array-Literal, ein generischer oder Lambda-Parameter: unveraendert
  (Laufzeit); keine neuen Laufzeit-Einheitenpruefungen am Aufruf (der Code bleibt gleich).
- Operatoren (`operator*`, `operator==`, ..., `operator[]` lesen/schreiben) werden wie Aufrufe gewaehlt und geprueft: die Kandidaten der Klasse des
  linken Operanden, der rechte (Index; Index und Wert) als Argument. Ein gewaehlter Operator gibt dem Ausdruck seinen Ergebnistyp (`Box c = b *
  Color.Red`, `b *= 2` und `bool x = b < 5` brauchen in strict keinen Cast mehr; bei Laufzeitwahl der gemeinsame Ergebnistyp aller Ueberladungen).
  `TC002`, lax wie strict, wo die Typen bekannt sind: mehrere Ueberladungen und keine nimmt den Operanden ("No operator '*' of 'Box' takes (Shade) -
  the candidates are operator*(int), operator*(Color)"); ein einzelner Operator, dessen Parameter ihn nie nimmt ("Cannot assign ... to parameter 'i' of
  'operator[]' of 'One' ..."); ein Objekt, dessen Klasse (und keine abgeleitete) den Operator nicht hat - der eingebaute nimmt kein Objekt, ausser
  `==`/`!=` und `+` mit einem String rechts; ein Objekt nur rechts (`2 * box`: es zaehlt nur der linke Operand, SPEC 5.11). Kein Urteil: rechter
  Operand `any` oder nicht voll bekannt, links ein Interface oder eine nicht voll bekannte Klasse, eine abgeleitete Klasse mit passender Ueberladung,
  Typparameter der Klasse; im Ausdrucksbaum vom Modus. Ein zusammengesetzter Zuweisungsoperator ist Operator plus Zuweisung und folgt dem. Doppelte
  Operator-Signaturen waren schon `E4000` (die Meldung nennt bei GetIndex/SetIndex jetzt `operator[]`). Laufzeit (VM, nativ) war schon richtig und
  gleich: Wahl nach den Punkten von 5.4.3 (Enum eigener Typ), passt keiner, laeuft der erste und seine Parameterpruefung wirft. Nicht geaendert: die
  eingebauten Operatoren unter sich (`true * 2`, `"a" - 1`) bleiben Laufzeitfehler; es gibt keine ueberladbaren unaeren Operatoren und keine
  Konvertierungen. Typpruefer: typechecker3.c InferClassOperator/ClassOperator/IndexOperator, ExtensionNoOverloadFits/CheckExtensionArgument. Konformanz
  types 3034-3037, native 5393/5394.

**Nachtrag 14.12.2026 (4): die eingebauten Operatoren unter eingebauten Typen, `any` am einzelnen Operator, die Laufzeitmeldung ohne Artikel**
(Entscheidungen des Besitzers zu den offenen Punkten von (3)):
- A. `b[1] = 5` mit nur `operator[](int, string)`/`operator[](Color, string)` bleibt `TC002`, obwohl die Laufzeit die Zahl in den `string`-Parameter
  als Text nehmen wuerde ("this case must be cast explicitly"): der Text wird ausdruecklich uebergeben, `5.ToString()` oder `"" + 5` (`5!string`
  macht keinen Text, `TC013`). SPEC 5.4.3.
- B. Ein Operand `any` am einzelnen Operator seines Symbols einer Klasse (auch `operator[]`, Index) und ein Argument `any` an der einzelnen
  Methode eines Namens einer Basistyp-Erweiterung (`"a".PadLeft(k)`) bekommen, was eine einzelne Methode zu einem `any`-Argument sagt: lax
  Warnung, strict Fehler ("Cannot assign a value of type 'any' to parameter 'o' of 'operator-' of 'One' of type 'One' without a cast - ...").
  Mehrere Ueberladungen: weiter nichts (die Werte waehlen). Typpruefer: typechecker3.c ClassOperator, ExtensionDynamicArgument.
- C. Die eingebauten Operatoren werden zur Uebersetzungszeit geprueft, wo beide Typen bekannt sind - `TC002`, lax wie strict (SPEC 1.1):
  Arithmetik (`+ - * / % ^`) und Ordnung (`< <= > >=`) nehmen Zahlen (`int`, `float`, `word`, Enum-Wert, `char`), die Bitoperatoren
  (`& | # << >> >>>`) dieselben ohne `float`. **Ein `char` ist sein Code, ein `int`** (`'a' + 1` ist 98, `c * 1.5` ein float, `w + c` ein word,
  `c < 100` und `c == 97` vergleichen den Code wie `1 == 1.0`); das war vorher auch zur Laufzeit ein Fehler ("Type Char is not numeric.") und
  gilt jetzt in VM und nativ (fire_rt.h charOperands, auch der Debugger-Ausdruck). **Ein `bool` ist keine Zahl**: `true * -1` ist
  `TC002` ("... takes no bool ('bool' * 'int') - write 'true!int' for its number (true is 1, false 0)"; `&`/`|`/`#` zweier bools: `&&`/`||`/`!=`);
  `true!int * -1` ist ein `int` (-1) - `b!int` gibt es seit heute (vorher "Cannot coerce type Bool to Int."). Das ist die Empfehlung (gerader:
  wie `int x = true` und Enums mit `!int`); der Besitzer bestaetigt sie noch. Die andere Wahl ist je eine Zeile: `TC_BOOL_IS_NUMBER`
  (typechecker2.c) und `FIRE_BOOL_NUMBER` (fire_rt.h). **Ein `string`** verbindet mit `+` (links oder rechts, mit jedem Wert - unveraendert)
  und vergleicht sich mit einem string (`<` ...); jeder andere Operator mit einem string ist der Fehler ("The built-in operator '-' takes no
  string ('string' - 'int') - only '+' joins texts"); Arrays und Lambdas nehmen an keiner Arithmetik teil, ein float an keinem Bitoperator.
  Nicht beurteilt: `==`/`!=` (verschiedene Arten sind ungleich, kein Laufzeitfehler), `&&`/`||` (Bedingungen, `TC001`), `??`, Objekte (5.11),
  `undefined`, `any`. Ein Operand `any` am eingebauten Operator meldet nichts: der eingebaute Operator ist wie eine Methode mit mehreren
  Ueberladungen (int, float, word, string ...), die Werte waehlen, und das Ergebnis ist `any` (in strict braucht es beim Speichern ohnehin einen
  Cast). Ergebnistypen: `int`/`char` mit `int`/`char` -> `int`, mit `float` -> `float`, mit `word` -> `word`, `b!int * int` -> `int`.
- D. Die Laufzeitmeldung einer Deklaration mit Klasse, Enum, Typparameter oder generischer Klasse raet keinen Artikel mehr ("Parameter 'o' is
  an One"): "Parameter 'o' is of type One, not Int.", "... is of type Dog and never undefined.", "... is of type Bag<int>, not Bag<string>.",
  "An element of an array of Cat must be of type Cat (or undefined), not Int." (VM und nativ, JSON ebenso); die festen Arten bleiben ("is an
  int", "is a string"). Nicht geaendert: die Warnungen des VM-Dangling-Watch ("of a Shelf", nur VM).
Fallout: kein Paket, keine App, kein Beispiel, keine Vorlage traf C (Pakete in zwei Durchgaengen 0 Fehler; spark, Erweiterungen, ember, Samples,
Vorlagen: dieselben Meldungen wie vorher); B gibt in den Paketen 19 neue lax-Warnungen (`Substring`/`IndexOf` mit `any`-Argument in http, regex,
ui, ui.code; `list[x]` mit `x` any in assistant, circuits, circuits.ui) - die Laufzeit prueft sie wie bisher. Getroffen wurden nur Tests: native
0070 (Laufzeitfehler mit Literalen, jetzt ueber `any`), 2222 (`t!` mit int-Anker: `true` wird 1), die erwarteten Texten "is of type". Konformanz types 3034/3035
(B), 3044 (lax), 3045 (strict), 3046 (char strikt typisiert), native 5398 (VM und nativ: char als Code, `b!int`, Laufzeitfehler ueber `any`).

**Nachtrag 14.12.2026 (5): `==`/`!=` zweier Arten, die nie gleich sind, ist `undefined`; `&&`/`||` nehmen nur bools; eine Bedingung ist wahr,
falsch oder undefined (der Zweig `undefined { }`, dreiwertige Logik); `-c` und `~c`**
(Entscheidungen des Besitzers zu dem, was (4) nicht beurteilte):
- A. "Das Ergebnis ist ja tatsaechlich nicht definiert": fuer `==`/`!=` gibt es fuenf Arten - **Zahl** (`int`, `float`, `word`, `char` als sein
  Code, Enum-Wert), **bool**, **string**, **Array** (auch ein Byte-Puffer), **Lambda**. Zwei Werte zweier verschiedener Arten sind nie gleich, ihr
  `==` und ihr `!=` ist zur Laufzeit `undefined` (VM, nativ und der Ausdruck des Debuggers; fire_rt.h fire_neverEqual/opEqV/opEqC). Nicht
  betroffen: `undefined` auf einer Seite (`x == undefined` bleibt der Test, `false` fuer einen Wert), ein Objekt (sein `operator==`, sonst die
  Identitaet - `false` gegen einen Wert anderer Art wie bisher; ein Objekt gegen eine Zahl ist damit *keine* der Paarungen, offen s. u.), ein
  Zeiger, zwei Werte einer Art, Zahlen untereinander (`1 == 1.0`, `c == 97`, `Color.Red == 0` - ein Enum-Wert ist eine Zahl wie in der Matrix
  von (4), `e == 1` war und bleibt erlaubt). Als Bedingung ist es ein undefined wie jedes andere (D.: kein `then`; der fusionierte Sprung
  `JumpIfNotEq` springt ebenso). Uebersetzungszeit,
  wo beide Typen bekannt sind: **`TC043`, eine Warnung in lax und strict** ("'string' == 'int' is undefined at run time, not false: a string and a
  number are never equal - ..."). Der statische Typ des Ausdrucks ist dann ein `bool`, der undefined sein kann (NUL_MayBeUndefined): nicht
  `undefined` selbst, denn ein Operand, der undefined sein kann, macht `false` daraus, und nicht `any` - `bool r = "1" == 1` ist nicht
  "bekannt falsch" (ein `bool` haelt undefined), die Warnung sagt es schon. Die **Faelle eines `switch`** (`__switch == v`) nehmen kein
  undefined: ein Fall anderer Art passt nicht (neuer Opcode `EqCase`, 172; `case != v` ist `EqCase` + `LogicalNot`), sonst wuerde jedes
  `switch` ueber `any` mit Faellen verschiedener Arten werfen; wo die Typen bekannt sind, `TC043` "The case never matches".
- B. **`&&`/`||` nehmen nur bools**: ein Operand eines bekannten Typs, der kein `bool` ist, ist `TC002`, lax wie strict ("The built-in operator
  '&&' takes only bools ('int' && 'bool') - write 'n != 0'"; `s != ""` fuer einen string, `o != undefined` fuer Objekt, Array, Lambda). Ein
  Operand `any` ist wie ein `any`-Argument einer einzelnen Methode (B von (4)): lax Warnung, strict Fehler (`TC001`, "... to an operand of '&&'
  of type 'bool' without a cast - write 'x!bool' ..."). Unveraendert: `!x` und die Bedingungen (`if`/`while`/`for`/`?:`) - ein bekannter Typ,
  der kein bool ist, `TC001` (lax Warnung), `any` meldet nichts (offen s. u.).
- C. `-c` und `~c` eines `char` sind ints (sein Code negiert/komplementiert: `-'a'` ist -97, `~'a'` -98), VM und nativ; vorher "Type Char is
  not numeric." / "'~' expects int, not Char.".
- D. **Eine Bedingung ist wahr, falsch oder undefined** (Besitzer: "Ein normaler (nicht defined) bool darf ja auch undefined sein. if {}
  reagiert auf true. false und undefined fallen durch. undefined {} faengt nur undefined. else {} faengt false und undefined, wenn es noch nicht
  gefangen wurde. else und undefined duerfen vertauscht werden ..."; bestaetigt mit "Kurzschluss beibehalten, wobei wir && und || dann in
  beide Richtungen so behandeln sollten. undefined && x ergaebe also auch false, undefined || true ergaebe true."). Vorher warfen `if
  (undefined)`, `while`/`for`/`do` darauf und `undefined ? a : b` "A condition must be a bool, not Undefined.", `undefined && x` und
  `undefined || x` dasselbe, `!undefined` "'!' (negation) expects bool, not Undefined."; die *rechte* Seite von `&&`/`||` wurde nicht
  geprueft (`true && undefined`, `false || undefined` waren `undefined`). Jetzt, VM, nativ und Debugger gleich (SPEC 5.10.1):
  `if (c) { A } undefined { U } else { E }` - true A, undefined U (ohne `undefined`-Zweig E), false E; `undefined` und `else` in beliebiger
  Reihenfolge, je hoechstens einmal (`E3177`), immer ein Block; in einer `else if`-Kette gehoert der Zweig zum naechsten `if` (ein aeusseres
  undefined ohne eigenen Zweig geht in sein `else`). Mehrdeutig ist nichts: `undefined {` am Anfang einer Anweisung uebersetzte vorher nicht
  (`undefined` begann die Deklaration einer Funktion). Der Zweig ist ein Feld der if-Anweisung (Dup, IsOfType undefined vor dem Test), keine
  Umschreibung auf eine Hilfsvariable - so bleibt die Verengung (`x != undefined`, Muster) im `then` erhalten. Schleifen enden auf undefined;
  `c ? a : b` ist bei undefined `undefined`, keine Seite wird ausgewertet; `!undefined` ist `undefined`; `&&`/`||` dreiwertig (Kleene) mit
  Kurzschluss: `false && x` false, `true || x` true ohne x; links undefined: x laeuft, `undefined && false` false, `undefined || true` true,
  sonst undefined (neue Opcodes `AndRight` 173 / `OrRight` 174 nach der rechten Seite; `JumpIfFalsePeek`/`JumpIfTruePeek` springen auf
  undefined nicht). Ein Haltepunkt mit einer Bedingung, die undefined ist, haelt nicht. Typpruefer: `!`, `&&`, `||` zweier `defined bool`
  sind `defined bool`, mit einem Operanden, der undefined sein kann, kann es das Ergebnis sein (`TC022` in einen `defined bool`), sonst ein
  einfacher `bool`; `==`/`!=`, das keine zwei nie gleichen Arten treffen kann (eine Art, oder ein Objekt/undefined auf einer Seite), ist
  `defined bool`, mit `any` ein einfacher `bool`; `<`, `is of` usw. waren schon `defined bool`. **`TC044`** (immer eine Warnung): ein
  `undefined`-Zweig einer Bedingung, die `defined bool` ist, laeuft nie.
Fallout: Pakete in zwei Durchgaengen 0 Fehler, kein `TC043`, kein `TC002` an `&&`/`||`; 23 neue lax-Warnungen fuer einen `any`-Operanden von
`&&`/`||` (ui 9, mcp 3, circuits.ui 2, net 2, ui.docking 2, graphics, http, markdown, net.channel, reflection je 1 - meist `x == y || a.M()`
mit einem Aufruf auf `any`); ember 6, spark (Loesung, `--check --all`) 11 derselben Art; Beispiele und Vorlagen dieselben Meldungen wie vorher.
Paket-Tests graphics, ui, markdown, services (spark), forge gruen. Konformanz types 3080 (lax), 3081 (strict), 3082 (`&&`/`||` lax), native
5430 (VM und nativ); 3044/3045 melden fuer ihr `i == b`/`s != c` jetzt `TC043`. Fallout von D.: Pakete (62, zwei Durchgaenge), spark,
ember, Beispiele - dieselben Meldungen wie vorher, kein `TC044`, kein neues `TC022`; Paket-Tests gruen; die Konformanz erwartete nirgends das
Werfen eines undefined in einer Bedingung ausser 5430 (angepasst). Neu: native 5431 (Wahrheitstafeln, beide Reihenfolgen, `else if`,
Schleifen, `?:`; VM und nativ), syntax 0790 (`E3177`)/0791, types 3083 (lax)/3084 (strict). Was sich zur Laufzeit aendert, wo Code sich auf
das Werfen verliess: `if (!flag)` mit einem nie gesetzten (einfachen) `bool` warf, laeuft jetzt in sein `else`; `x == true` mit einem Wert
anderer Art (JSON, Einstellungen) geht wie vorher (`false`) nicht ins `then`, `x != false` dagegen ging hinein (`true`) und geht jetzt ins
`else`; Bytecode, der vor D. uebersetzt wurde (`JumpIfFalsePeek` + `Pop`), macht aus `undefined && true` `true` - Pakete neu bauen.
Offen: (1) ein Objekt gegen einen Wert einer der fuenf Arten (ohne passenden `operator==`) bleibt `false` - auch `undefined`? (Empfehlung:
nein, die Klasse entscheidet); (2) die Bedingungen und `!` mit einem bekannten Typ, der kein bool ist, wie `&&` zum Fehler machen ("condition
must be a bool"), und `any` dort wie bei `&&` melden? (Empfehlung: ja, eine Regel fuer alle Stellen, die einen bool verlangen); (3) die
Redewendung `x != false` (s. o.) - eine Warnung, wo `x` `any` ist? (Empfehlung: nein, `x == true` ist die sichere Form; in der Dokumentation
nennen); (4) eine Bedingung, die ein `bool` ist, der undefined sein kann (`NUL_MayBeUndefined`, etwa ein `bool` ohne Wert), ohne
`undefined`-Zweig: melden? (Empfehlung: nein - "else faengt false und undefined" ist die Regel des Besitzers).
- E. (Nachtrag zu den offenen Punkten) Besitzer zu (2): "Das sollte so sein" - **`!x` und jede Bedingung nehmen nur bools**, wie `&&`/`||`:
  ein bekannter Typ, der kein `bool` ist (Zahl, `char`, Enum-Wert, string, Objekt, Array, Lambda), als Bedingung (`if`, auch mit
  `undefined`-Zweig, `while`, `for`, `do`, `?:`) oder als Operand von `!` ist `TC002`, lax wie strict ("A condition must be a 'bool', not 'int' -
  write 'n != 0'", "The built-in operator '!' takes only a bool ('int') - write 'n == 0'"; fuer `!` der umgekehrte Test: `s == ""`,
  `o == undefined`); vorher `TC001`, lax eine Warnung. `any` dort wie bei `&&`/`||`: `TC001`, lax Warnung, strict Fehler (vorher meldete es
  nichts). Ein `bool`, der undefined sein kann, `undefined` selbst und ein Typparameter: nichts. Zur Laufzeit unveraendert: eine Bedingung, die
  kein bool ist, wirft `ArgumentException` "A condition must be a bool, not Int.", `!5` "'!' (negation) expects bool, not Int."
  (typechecker1.c CheckBoolValue). Zu (3) und (4) wie empfohlen: `x == true` ist die sichere Form fuer einen Wert, der kein bool sein muss
  (SPEC 5.10.1, Sprache "Operators"/"Control flow"); (4) meldet nichts. Zu (3) dann der Besitzer: "Da sollten wir allerdings warnen, wenn so eine
  Situation moeglich ist", eingeengt auf `!=`: **`TC043` auch fuer ein `!=` (und `!(a == b)`), das zwei nie gleiche Arten treffen *kann*** - ein
  Operand `any` (gleich woher: deklariert, JSON, ein Member eines unbekannten Typs), der andere eine der fuenf Arten ("'any' != 'bool' may be
  undefined at run time, not true: when 'x' is not a bool ... - 'if (x == true)' is the safe test ..."; sonst "cast it first ('x!int') ... or
  test it ('x is of int')"), immer eine Warnung. Nicht fuer `==`: ein `==`, das undefined wird, landet im `else` wie das erwartete `false`; ein
  `!=`, das undefined wird, landet ebenfalls im `else`, erwartet war aber `true`. Nicht fuer `undefined`, Objekte, `any` auf beiden Seiten, die
  Faelle eines `switch` (typechecker2.c CheckMayNeverEqual). Fuer `==` und `!=` gemessen waren es in den Paketen 227 Warnungen (davon 24 an
  `!=`) - daher die Einengung.
  Fallout: Pakete (62, zwei Durchgaenge) 0 Fehler, kein neues `TC002` (kein Paket hatte eine Bedingung oder ein `!` eines bekannten
  Nicht-bool); neu 72 lax-Warnungen `TC001` fuer eine Bedingung oder ein `!` auf `any` und 24 `TC043` an `!=` (data 5, ui 3, circuits.ui 3,
  reflection 2, http.rpc 2, circuits 2, ai.models 2, ui.docking, http.pages, gpio, data.memory, assistant je 1). spark (Loesung `--check
  --all`): 39 `TC001` + 15 `TC043`; die Erweiterungen ausserhalb der Loesung (mesh 1, hex 1, datamodel 8, markup 10, circuit 10, blocks 4): 34
  `TC001`; ember 4 `TC001` + 2 `TC043`; Beispiele (24) und Projektvorlagen (Terminal, Library): dieselben Meldungen wie vorher. Kein Code
  musste geaendert werden. Tests: types 3085 (lax)/3086 (strict) Bedingungen und `!`, 3087 (lax)/3088 (strict) `!=` mit `any`; 3081/3082
  erwarten jetzt `TC002`; native 0070 geht fuer das Werfen zur Laufzeit ueber `any`.
- F. Besitzer zum Fallout von E.: "Mach das bitte" / "Alles klar, ich bitte drum" - (1) ein `switch` ueber `any` (oder `undefined`) meldete
  `TC020`/`TC019` fuer die Hilfsvariable des Compilers (`__switchN__`, ebenso `__withN__` eines `with`): der Parser markiert sie
  (FcVarDeclStmt.isGenerated), die Typpruefung meldet ihren Typ nicht (types 3089). (2) Die 191 Stellen in unserem Code sind im Code behoben,
  mit demselben Ergebnis zur Laufzeit: ein Wert, der sicher einer Art ist, bekommt seinen Typ oder einen Cast (`x!string` - undefined bleibt
  undefined); ein bool in einem `any` (Lambda, Native, Einstellung, JSON) `x == true` bzw. fuer `!x` `x == false`; `v != 0`/`v != ""` eines
  Werts unbekannter Art `v is of string s && s != ""` bzw. `is of int`/`is of float` und undefined fuer eine andere Art wie vorher; ein
  Interface gegen `undefined` (der Checker typisiert es `any`, weil eine Klasse `operator==` erklaeren koennte) `x?.M()`, wo der Rumpf dieser
  eine Aufruf war, sonst `x is of I`; ein Objekt gegen ein `any` mit dem Objekt links (dann eine einfache Identitaet). Danach melden Pakete,
  spark (Loesung und Erweiterungen) und ember keines der beiden mehr und keine neue Meldung (einige `TC001`-`TC003` an denselben Stellen fallen weg).
- G. Besitzer: "Ja, korrigiere den Typpruefer fuer Vergleiche mit undefined. Ausserdem muessten wir doch vorab schon herleiten koennen, welche
  Operatorueberladungen existieren." (1) Geprueft: `x == undefined` ist **nicht** immer ein `bool` - die Klasse von `x` entscheidet (Offen (1) von (5):
  Empfehlung "die Klasse entscheidet"): hat sie einen `operator==`, ruft die VM ihn mit `undefined` auf, nativ ebenso (OP_Eq/JumpIfNotEq,
  vmBinaryOperator; nur `undefined` auf der *linken* Seite und `!=` ohne `operator!=` rufen nichts). Die Sprache ist nicht geaendert; "immer bool" gilt
  daher nur, wo kein solcher Operator existiert. (2) Das ist die Herleitung: der Typpruefer liest alle Quellen des Laufs (Prelude, Pakete, Bibliotheken,
  Programm - ROADMAP 24) und kennt die Operatoren vorab (PlainComparison, typechecker2.c; vorher war nur eine vollstaendig bekannte *Klasse* ein `bool`, jedes
  Interface und jedes `any` links `any`). Eine Klasse: sie und ihre abgeleiteten; ein **Interface**: es selbst und jede Klasse, die es implementiert
  (direkt, ueber ein Interface oder eine Basisklasse; hat eine davon eine Basis, die der Pruefer nicht kennt: `any`); `any`/`object` links: jede Klasse
  des Laufs (wie schon beim `+` mit einem Text); `operator==` und `operator!=` sind zwei Operatoren, ebenso die der Ordnung. Ohne Treffer ist der Vergleich
  ein `bool` (auch `s != undefined` eines Interfaces, `a == obj` eines `any`), mit Treffer bleibt es `any` wie bisher. Gemerkt je Operator und Typ.
  **Grenze, entschieden:** der Lauf ist alles, was der Pruefer weiss - ein Paket wird allein mit den Klassen seines Laufs geprueft, eine Klasse eines
  spaeteren Programms oder Plugins, die das Interface des Pakets mit einem `operator==` implementiert, fehlt dort. Das aendert nur, was gemeldet wird
  (eine Bedingung `any` waere `TC001`); der erzeugte Code liest den Typ nie (VM und nativ sehen das Objekt) und ruft den Operator, wo es ihn gibt. Eine
  Ausnahme fuer exportierte Interfaces haette dieselbe Luecke bei den Klassen (die Sprache kennt kein `sealed`, eine abgeleitete Klasse eines Pakets kann
  ebenso einen Operator haben - das war schon vorher so) und die 75 Stellen wieder `any` gemacht. (3) Messung (Pakete `install-standard` + `build
  Packages.firesln --all --check`, spark `--all --check`, Erweiterungen ausserhalb der Loesung, ember), Warnungen vorher -> nachher (alle Arten, davon
  `TC001`): Pakete 803 (309) -> 801 (307), spark 330 (89) -> 320 (79), ember 30 (16) -> 25 (11), blocks 14 (10) -> 6 (2), circuit 22 (18) -> 13 (9),
  datamodel 10 (6) -> 4 (0), markup 32 (17) -> 16 (1), mesh 3 (3) -> 2 (2), hex und image 0 -> 0; es fallen 57 weg (32 `&&`-, 24 `||`-Operanden und ein
  `bool quiet =`, die ein Vergleich mit `any` als Ergebnis waren), keine kommt hinzu; `TC043` und `TC001`/`TC002` an Bedingungen und `!`: 0 vorher und
  nachher. Die 75 Stellen aus F, die nur wegen des Interface-Vergleichs umgeschrieben waren (`x?.M()`, `x is of I`, `!(x is of I)`), sind wieder
  `x != undefined`/`x == undefined` (Pakete: http 11, data, markdown, mcp, ui.code je 1; spark: TextEditor 9, Workbench 4, Dienste 5, Extensions, Rename je 1; Erweiterungen:
  circuit 10, markup 10, datamodel 8, blocks 4, markdown 3, hex, mesh, packets, pixel, profile je 1); mit denselben Meldungen wie vorher. **Nicht angefasst:**
  zunächst die fünf Stellen in `tools/spark/app/Dialogs.fire` (3, `page`/`p.Page`) und `Prepare.fire` (2, `s.Hooks`); seit dem Umbau des Einrichtungsassistenten
  (26.12.2026) sind auch sie umgestellt. Nicht zurueckgenommen, weil sie andere Gruende hatten: `c is of string s` (assistant), `n is of int
  || ...` (data), `v is of int i` (data), die Casts und Typen. Tests: types 3090/3091 (kein Operator im Programm: `bool` fuer Interface, Klasse und `any`,
  lax/strict), 3092/3093 (der Operator einer Klasse, die das Interface implementiert, einer abgeleiteten Klasse, `==` und `!=` getrennt, `undefined`
  ruft den Operator; `any` bleibt, `TC001` als Bedingung), 3094 (der Operator eines importierten Pakets - `time` - macht `any == Objekt` zu `any`).

### D4. Ein Enum als Typargument ist zur Laufzeit bekannt

`Bag<Color>`: bisher ließ der Compiler das Typargument eines Enums zur Laufzeit leer - mit der Begründung, dass auch eine einzelne Deklaration
`Color c` zur Laufzeit nimmt, was kommt (der Typprüfer prüft sie). Dadurch typisierte `T items[]` für ein Enum nichts, `T is of Color` war falsch
und `T item` nahm jeden Wert. Jetzt (Wunsch des Benutzers) trägt das Typargument den vollen Namen des Enums: `T item` nimmt nur Werte dieses
Enums oder undefined, `T items[]`/`new T[n]` ist ein Array davon (wie `Color cs[]`), `T is of Color` stimmt; `List<Color>`,
`Dictionary<Color, V>`, `HashSet<Color>` prüfen so ihre Elemente. Compiler.TypeArgText, DeclaredType.ArrayOfTypeArg (ROADMAP 19).
Die Folgefrage ist D8.

### D3. Container zerstören, was ihnen gehört, wenn es herausfällt

`List`, `Dictionary` und `HashSet` zerstören bei `Remove`, `RemoveAt`, Überschreiben und `Clear` jedes Element, das ihnen gehört
(`x is from this`): im Aufruf erzeugt, mit `take` oder `x.TakeTo(dict)` übergeben, oder mit `Owns.Values`/`Owns.Keys` übernommen. Ein fremdes
Objekt (nur referenziert) fällt nur heraus; `Take`/`TakeAt` geben ein eigenes dem Aufrufer. Vorher galt das nur mit `Owns.Values`/`Owns.Keys`.
Umgesetzt im Prelude (`DropElement`, `Drop`), beschrieben in [Arrays und Listen](language/07-arrays-and-lists.md#containers-and-ownership-owns).

### D5. Ein `defined Dog`-Feld wird nativ weiter als „vielleicht undefined“ gelesen

Bevor der Konstruktor es setzt (Feld-Initialisierer, ein Basiskonstruktor, der eine überschriebene Methode ruft), ist es noch undefined. Gespart
würde ein Vergleich neben der ohnehin nötigen Prüfung, ob das Objekt lebt. Bleibt so (ROADMAP 19).

### D6. Arrays von Lambdas prüfen die Parameterzahl, nicht die Typen der Signatur

`lambda<int, int> fs[]`: ein Element ist ein Lambda mit zwei Parametern oder undefined - dasselbe, was eine einzelne `lambda<...>`-Deklaration
prüft. Die Typen der Signatur sind Hinweise für den Typprüfer; zwei Lambda-Arrays mit gleicher Parameterzahl gelten als gleich typisiert (SPEC 8.4.2).

### D7. `defined` für Objekte: der Konstruktor muss setzen

`defined Dog pet` hat keinen Nullwert: eine Variable braucht ihren Initialisierer, ein Feld ohne einen setzt jeder Konstruktor als eine seiner
Anweisungen, sonst ein Übersetzungsfehler. `defined string` beginnt bei `""`, ein `defined` Enum beim ersten Wert (SPEC 8.10b).

## Einstellungen und Fehlercodes in http, usb und xms öffentlich (26.12.2026)

**Frage:** Einige Einstellungen kann ein Programm nicht setzen, weil sie privat sind: `Http.Client` (TLS-Optionen, Zahl der Weiterleitungen), `Http.Download` (dazu Zeitlimit und User-Agent),
`Http.Server` (Lese-Zeitlimit, größte Anfrage), `Http.WebSocket` (größte Nachricht, ab wann komprimiert wird); die Codes von `UsbException` und `XmsException` sind nicht lesbar. Öffentlich machen?

**Antwort des Besitzers, 26.12.2026** (wörtlich): **"Öffentlich machen"**

Umgesetzt: `Client.Tls`, `Client.MaxRedirects`, `Download.Timeout`, `Download.MaxRedirects`, `Download.UserAgent`, `Download.Tls`, `Server.ReadTimeout`, `Server.MaxBodyBytes`,
`WebSocket.MaxMessageBytes`, `WebSocket.CompressFrom`, `Usb.UsbException.Code`, `XmsException.Code`. Fall: native/6548.

## Der UI-Designer: Teilung, Symbole, Größe des Fensters (26.12.2026)

**Wunsch des Besitzers, 26.12.2026** (wörtlich):

> * In der geteilten sicht des ui-designers sollte die ansicht vertikal geteilt sein und per button umschaltbar auf horizontal
> * Die Steuerelemente in der toolbox vom designer haben noch keine icons
> * Das fenster ist im vorschaufenster zumindest im screenshot viel zu groß. Es wäre schön, wenn der bereich des fensters in der vorschau nur so groß wie definiert ist. außerdem wäre schön, wenn man es in der vorschau größer und kleiner ziehen kann (mit rechteckigen griffen an den seiten) und automatisch die definition im code angepasst wird.

Bisher lagen Text und Vorschau nebeneinander; gelesen als: übereinander (Vorschau oben, Text unten) ist die Voreinstellung, ein Knopf stellt auf nebeneinander um.

Umgesetzt (`tools/spark/ext/markup`, beschrieben in [spark](tools/spark.md#the-markup-designer)):

* Teilung: `DesignSplit`; der Knopf in der Werkzeugleiste zeigt die Aufteilung, die Wahl gilt für alle offenen Designer (`markup.split`), der Teiler hat für jede
  Richtung einen eigenen Platz.
* Symbole: `ElementIcons`, eine Strichzeichnung je Element auf einem Raster von 16 x 16 in der Farbe der Zeile; Klassen des Projekts haben ein gemeinsames. Die
  Gliederung (Outline) zeigt keine Elemente des Markups, dort gibt es nichts zu ergänzen.
* Größe: das Fenster ist so groß wie definiert, auf einem dunkleren Grund, der scrollt; die Titelleiste zählt nicht mit. *Fit* (so groß wie der Bereich) bleibt als
  Werkzeug, ist aber nicht mehr die Voreinstellung.
* Griffe rechts, unten und an der Ecke schreiben beim Loslassen `Width` und `Height` (ein Schritt der Rücknahme, Raster, `MinWidth` bis `MaxHeight`, Escape bricht
  ab). Eine gebundene Größe hat keinen Griff.
* Dabei gefunden: `Settings.Watch` meldete einer Erweiterung mit einem Punkt im Namen (`spark.markup`) nie etwas; behoben.

### Kontextmenü des Designers, Eigenschaften des Fensters (26.12.2026)

**Wunsch des Besitzers, 26.12.2026** (wörtlich):

> Haben wir schon ein Kontextmenü im Designer?
>
> ich würde mir folgendes vorstellen:
>
> Ausfüllen (fügt Docking hinzu oder entfernt es)
> Events -> (Submenü mit den Events, öffnet automatisch das gebundene Event im Code-Behind oder legt es vorher an. eine richtige methode wäre toll. gibt es den codebehind noch nicht, wird er nach rückfrage erstellt)
> Zum Tag (setzt den cursor im markup auf den anfang des tag)
> -
> Alle auswählen
> Children auswählen
> -
> Ausschneiden
> Kopieren
> Einfügen
> Löschen
> -
> Nach vorne
> Nach hinten
>
> Die letzten beiden einträge (nach vorne/nach hinten) sollten den nächstgeeigneten zindex für das element suchen und setzen, damit die funktion erfüllt wird.
>
> Außerdem: funktioniert das property-window in zusammenspiel mit dem designer schon? wenn das fenster ausgewählt wird, sollten auch dessen properties da erscheinen. nicht nur child elemente

**Dazu, 26.12.2026** (wörtlich): **"Am liebsten soll das menü auch symbole haben"**

**Danach, 26.12.2026** (wörtlich): **"Eigenschaften und Ausrichten darf auch gerne drin bleiben, das ist gut."** und **"Please put "Bring forward" and "Send backward" right beneath "bring to front" and "send to back" between the items and the seperator below. Also "Select parent" should be next to "Select children""**

Umgesetzt am 26.12.2026 ([spark.md](tools/spark.md#the-markup-designer)): die Einträge in der gewünschten Reihenfolge, jeder mit Symbol; *Eine Ebene nach vorne/hinten* steht
unter *Nach vorne/hinten*, *Elternelement auswählen* neben *Children auswählen*, *Ausrichten* und *Eigenschaften* immer sichtbar (deaktiviert, wo sie nichts tun können). Ein neu
geöffneter Designer hat das Fenster ausgewählt, das Eigenschaften-Fenster zeigt dessen Werte. Events von `Window` und `View`: siehe unten.

**Frage** (26.12.2026): Sollen `Window` und `View` in FXML eigene Events bekommen, z. B. `OnClosing`? **Antwort des Besitzers, 26.12.2026** (wörtlich): **"Ja bitte gib denen auch events."**
Dazu seine Frage zur Methode, die nach dem Entfernen eines Events im Code-Behind stehen bleibt: **"Wieso kompiliert es mit der geistermethode im code behind nicht? referenziert die irgendwas nicht
existentes?"** - sie ist mit `override` markiert, und die aus dem Markup erzeugte Basisklasse hat die Methode ohne das Event nicht mehr (`TC015`). Beim Entfernen eines Events im
Designer räumt spark die Methode mit auf (leer: weg, sonst fällt das `override`).

Umgesetzt am 26.12.2026 ([markup.md](ui/markup.md#events-of-the-window-and-of-a-view), [windows.md](ui/windows.md#closing-a-window), [spark.md](tools/spark.md#the-markup-designer)): `Window` hat
`OnLoaded`, `OnClosing` (gibt `false` zurück: bleibt offen), `OnClosed`, `OnActivated`, `OnDeactivated`, `OnResize`, `OnKeyPreview`, `OnDrop`; `View` hat `OnLoaded`, `OnUnloaded`, `OnResize`,
`OnKeyPreview` und die Drag-Events der Elemente. Auch `Close()` fragt `OnClosing`, wie WinForms und WPF. `OnTick` bleibt eine Methode. `TC015` nennt das Markup, dem das Event fehlt. Ändert jemand den Text des
Markups von Hand, bleibt der Code-Behind, wie er ist. Nicht auf echtem Windows geprüft.

**Frage** (26.12.2026): Soll auch ein `Close()` aus dem Code vorher `OnClosing` fragen? **Antwort des Besitzers, 26.12.2026** (wörtlich): **"Ja, so lassen"**. Stand: so gebaut.

## Die Farben des Code-Editors in spark (26.12.2026)

**Wunsch des Besitzers, 26.12.2026** (wörtlich): **"Der hintergrund hinter den zeilennummern und co im codeeditor ist im hellen modus schwarz. das sollte nicht sein."**

**Dazu, 26.12.2026** (wörtlich): **"Können wir außerdem das farbthema des editors wieder an das von spark anpassen? Wir hatten im c#-spark extra ein mapping."**

**Umgesetzt** (26.12.2026):

* Der Editor nimmt seine Farben neu vom Thema, wenn es zwischen hell und dunkel wechselt (vorher nur beim ersten Zeichnen); eine Palette, die ein Programm selbst
  setzt, bleibt. Die Graphen des Runtime-Bereichs werden beim Wechsel ebenfalls neu gezeichnet.
* Die Zuordnung ist die des C#-spark (`EditorTheme.cs`, `EditorRendering.cs`): Schlüsselwörter Magenta, Typen Violett, Texte Gelb, Zeichen Weinrot, Zahlen Orange,
  Kommentare Grau, der Rest in der Textfarbe. Sie steht in `UI.SparkTheme.CodeColors(dark)` und gilt über `Theme.CodeColors` auch für die Codeblöcke in Markdown.
* Das C#-spark kannte nur dunkel. Für hell sind es dieselben Farbtöne, dunkler (ein Vorschlag, vom Besitzer noch nicht angesehen).

**Dazu, 26.12.2026** (wörtlich): **"Können wir noch eine extra farbe für klassen- und interfacenamen einbauen?"**

**Umgesetzt** (26.12.2026): `TokenKind.ClassName`, in spark Flieder (dunkel) und Blauviolett (hell); Enums zählen mit. Der Lexer sieht nur eine Zeile und erkennt die Namen
an ihrer Stelle (hinter `class`, `new`, `is of`, als Basis, vor einem Namen, in Typargumenten und Casts, vor einem Member wie `Math.Round`), nicht an der Deklaration -
dafür gilt es auch in Markdown und Vorschauen ohne `forge serve`. Grenze: ein statisches Feld mitten in einer Kette (`Shelf.Last.Top`) kann als Klasse gelten.

## Die VM schneller machen (26.12.2026)

**Wunsch des Besitzers, 26.12.2026** (wörtlich): **"Lass bitte im hintergrund einen agenten schauen, ob wir die vm optimiert bekommen. die ist an vielen stellen mindestens 50x langsamer. Ich denke, da
könnten wir noch ein bisschen rausholen"**

Umgesetzt am 26.12.2026: 29 bis 61 % weniger CPU-Zeit ([BENCHMARKS.md](BENCHMARKS.md), Teil 11; [VM_C.md](spec/VM_C.md)).

**Frage** (26.12.2026): Als Nächstes den billigeren Befehl für Blöcke bauen, die keine eigenen Objekte halten? Typisierte Register-Befehle (eine zweite Bytecode-Form) würde ich zurückstellen.
**Antwort des Besitzers, 26.12.2026** (wörtlich): **"Block-Befehl bauen"**.

Umgesetzt am 26.12.2026, aber ohne neuen Befehl in der Datei: die VM erkennt beim ersten Aufruf einer Funktion selbst, welche Blöcke keinen eigenen Scope brauchen, und legt eine Besitzliste erst an, wenn ein Block wirklich etwas
übernimmt ([VM_C.md](spec/VM_C.md#blöcke-ohne-eigenen-scope)). So gewinnen auch Blöcke mit `any`, alte `.fbc` laufen schneller, und forge und der native Weg bleiben, wie sie sind. Gemessen ([BENCHMARKS.md](BENCHMARKS.md), Teil 12):
bis 14 % weniger Instruktionen; 9 bis 18 % weniger CPU-Zeit bei Programmen mit typisierten lokalen Variablen, keine messbare Änderung bei den neun Vergleichsprogrammen und solchen, die in jeder Runde ein Objekt anlegen.

## Offene Punkte der Grafik (26.12.2026)

Zur Liste der offenen Punkte ("Grafik: Unter Wayland wird jedes Bild kopiert, beim GPU-Warten läuft die CPU mit, dazu die offenen Scene3D-Punkte wie Culling und LOD") **der Besitzer, 26.12.2026**
(wörtlich): **"Punkt 22 ist mir auch noch wichtig"**. Stand: gebaut - die Anzeige
([UI_PLATFORM](spec/UI_PLATFORM.md): Wayland kopiert und zeigt nur, was sich geändert hat, in Ruhe nichts; DirectComposition wartet mit einem Event auf die GPU) und in Scene3D Culling pro Objekt,
Teile (`obj.Parent`), LOD (`obj.AddLod`, `model.Simplified`), Mipmaps (`texture.Mipmaps`) und Picking (`cam.Pick`), siehe [3D scenes](graphics/3d.md). Offen: eine Raumstruktur (Portale, Gitter)
([Roadmap 16.1](ROADMAP.md#161-offen)).

**Frage** (27.12.2026): Sollen Mipmaps auf dem PC standardmäßig an sein (auf DOS und dem ESP32 sind sie aus)? **Antwort des Besitzers, 27.12.2026** (wörtlich): **"Ja mipmaps sollten an sein"**
Stand: so gebaut.

## Fünf Fragen zu Schaltplan, Zuweisungen, Zeitlimits, breiten Elementen und `resume` (27.12.2026)

**Fragen** (27.12.2026; Empfehlung überall ja):

1. `resume`: Soll die Exception `ResumeType` und `ResumeValue` bekommen, mit Prüfung des Werts schon beim `resume`-Aufruf?
2. `UI.CircuitView`: Soll es auch in eigenen Programmen standardmäßig dem Thema folgen?
3. `(b.p = 2.6)` bei einer Property: Soll der Ausdruck weiter den zugewiesenen Wert liefern, nicht den gespeicherten?
4. Zeitlimits: Sollen sie überall Zeitwerte wie `20s` annehmen, auch bei `Process.Run`?
5. `int[64]`-Elemente in schmalen Programmen: eine eigene Elementart bauen, damit sie nicht mehr abgeschnitten werden? Nur dort wäre `List<int[64]> f = new List<int>()` dann ein Fehler, wie es bei `List<int[32]>` schon ist.

**Antwort des Besitzers, 27.12.2026** (wörtlich): **"2 bis 5 bitte ja. Zu 1 schreibe ich dir noch was."**

Stand: 1 siehe unten. 2 umgesetzt (`ThemeColors` ist an; `false` gibt den eigenen dunklen Grund). 3 bleibt, wie es war (SPEC 8.2). 4 umgesetzt (`TimeSpan.LimitOf`, [die Zeitlimits](language/20-time.md)). 5 umgesetzt ([BYTECODE](spec/BYTECODE.md), Elementart 15, nur in Programmen mit schmalen `int`; ein solches Array ist dort kein `int[]`).

**Zu 1, der Besitzer, 27.12.2026** (wörtlich):

> Je länger ich über den rückgabewert bei resume nachdenke, desto schlechter kommt mir das vor.
>
> Mach dir bitte über folgende 2 Konzepte Gedanken:
> 1:
> Der werfende sollte über das weitere Vorgehen entscheiden. Nur bei internen Fehlern wie zb arithmetischen setzen wir dann undefined oder Default wert. Wenn sich kein Default herleiten lässt, aber defined erzwungen ist, werfen wir wieder. Hier kann in dem Sinne dann nicht resumed werden.
> Resume selbst nimmt keinen Wert mehr an. Das löst einige Probleme. U.a. ownership.
> Ein resume setzt dann immer direkt hinter dem throw fort. War das throw in einem Catch, geht es dort weiter. Das Catch könnte wieder eine Ebene tiefer resumen - zum nächstletzten throw.
>
> 2:
> Um besonders bei mathematischen ausdrücken, aber auch in jedem anderen Fall "sloppy" Fehlern vorzubeugen führen wir try-aufrufe auf andere weise wieder ein:
>
> try statement
>
> Versucht das Statement auszuführen. Wirft es, bricht das Statement ab, temporäre werden normal zerstört, und das Resultat ist undefined. Dementsprechend macht try das Ergebnis automatisch undefinable.
>
> try catching ExceptionType statement
>
> Tut dasselbe, fängt aber nur ExceptionType. Jede andere exception geht durch und muss normal gefangen werden.
>
> Man könnte dann bspw auch schreiben
>
> defined int port = (try ReadPort()) ?? 8080

**Dazu, 27.12.2026** (wörtlich): **"Sonst nehmen wir Catch als Keyword. Ohne geschweifte ist das eindeutig und wir sparen uns im zweiten Fall das catching"** - also `catch ReadPort()` und
`catch IOException ReadPort()`.

**Vorschlag dazu, 27.12.2026:** (a) `resume` geht nur, wenn hinter dem `throw` im selben Block noch Code steht - sonst läuft `if (b == undefined) { throw new Exception("no box") }  return b.N` nach dem `resume` mit
`b == undefined` weiter. (b) Nach `resume` gehört die Exception wieder dem, der sie geworfen hat (`var e = new PortMissing(); throw e; return e.Port`); ebenso nach `throw e` in einem `catch`. (c) Geht `resume` nicht, wirft der Aufruf
`e.resume()` selbst, aus dem Handler nach außen; dazu `e.CanResume`. (d) `catch` vor einem Ausdruck bindet stärker als `??`, aber schwächer als Rechnen und Vergleichen. `try take x`, `try x.TakeTo(...)` und die anderen bleiben, wie sie sind.

**Antwort des Besitzers, 27.12.2026** (wörtlich):

> 1: das würde ja durch das immer wieder werfen erledigt. Wird immer wieder resumed, returned die Methode nach dem Zugriffsfehler auf den nicht existenten member einfach undefined. Ist die Methode defined, wird die zweite identische exception an derselben Stelle (also direkt hintereinander) nicht mehr resumed. Das wirft dann der Handler wie in c). So vermeiden wir an der Stelle, aber auch direkt an anderen Endlosschleifen.
>
> Punkt 2 ist so ja super.
>
> Bau das gerne so wenn das so passt

Umgesetzt am 27.12.2026: `catch` vor einem Ausdruck ([SPEC 7.7](spec/SPEC.md#77-catch-in-front-of-an-expression), [Ausnahmen](language/14-exceptions.md#catch-in-front-of-an-expression)), ohne neuen Befehl.

Stand: Konzept 1 gebaut (`resume` ohne Wert, (b), (c), `ResumeException`: SPEC 7.5 und 7.6). (a) entfällt, (b) bis (d) gelten. `ResumeType` und `ResumeValue` entfallen, ebenso die Cast-Regel für den Wert von `resume` (26.12.2026).

## Vier Fragen nach dem Umbau von `resume` (27.12.2026)

**Fragen** (27.12.2026; Empfehlung überall ja):

1. Properties: Passt bei `a.p = v` der Wert nicht, bleibt nach `resume` der alte Wert, wie bei Feldern?
2. Fremde `catch` dazwischen: Überspringt `resume` ein `catch` für einen anderen Typ, das zwischen `throw` und Handler liegt?
3. Große Literale: Bleibt `list.Add(3000000000)` in Programmen mit 16- oder 32-Bit-Zahlen ganz, wenn der Parameter `int[64]` ist? Bisher wurde die Zahl still abgeschnitten.
4. Längen: Nehmen `Beep`, `Tone` und `mic.Record` auch Zeitwerte wie `2s`?

**Antwort des Besitzers, 27.12.2026** (wörtlich):

> 3: entweder bleibt das literal ganz oder wird schneidend gecastet oder es gibt eine exception.
> Das literal soll in dem Fall natürlich ganz bleiben. Es geht nur darum, dass stilles schneiden nie OK ist
>
> Den Rest kannst du gerne so übernehmen

Stand: 1 und 2 gebaut ([SPEC 7.5](spec/SPEC.md#75-default-behavior--resume)): Wo der Wert nicht zum Setter passt, läuft er nicht (auch `operator[]`), und ein `catch` für einen anderen Typ wird übersprungen, in jedem Programm; nur ein `finally` auf dem Weg
(auch das Ende eines `sync`-Abschnitts) baut die Wurfstelle vorher ab. 4 umgesetzt (`TimeSpan.LengthOf`, [die Zeitlimits](language/20-time.md#time-limits)): `Beep`, `Tone`, `Audio.Sound.Tone` und `mic.Record` nehmen einen Zeitwert, eine
`TimeSpan` oder Millisekunden. Zu 3 heißt das: Ein Literal wird nirgends mehr still abgeschnitten. Wo ein breites Ziel steht, bleibt es ganz; wo es in das schmale `int` des Programms soll, ist es ein Fehler
beim Übersetzen (der Wert ist dort schon bekannt), und `3000000000$int` schneidet ausdrücklich.

3 gebaut ([SPEC 8.2.2](spec/SPEC.md#822-program-wide-int-width-intwidth), "A literal is whole"): Ein Literal, das nicht in das `int` des Programms passt, hat den Typ `int[64]`; alles Weitere folgt
aus den Regeln für breite Zahlen. Kennt erst das laufende Programm den Wert (`any`, ein Enum-Wert, eine umgerechnete Einheit), wirft das Speichern in ein `int` die `OverflowException`. Pakete, die Farben in
einem `int` halten (`ui` und was darauf aufbaut), brauchten damit ein `int` von mindestens 32 Bits; seit Farben `int[32]` sind (siehe unten), gilt das nicht mehr.

## Länge von Arrays über dem `int` des Programms, Einheiten im Markup (27.12.2026)

**Frage** (27.12.2026): In Programmen mit 16-Bit-Zahlen meldet `new byte[100000].length` still `-31072`. Soll `.length` eine Exception werfen, wenn die Länge nicht ins `int` des Programms passt?
Dazu der Hinweis: Verzögerungen wie `HoverDelay` bleiben einfache Zahlen, weil das Markup keine Zeitwerte kennt.

**Antwort des Besitzers, 27.12.2026** (wörtlich):

> Also:
> Zuerst zu den Arrays: die Deklaration eines Arrays mit länge über dem nativen int wird damit ja unmöglich. Das müssen wir verbieten. Aber: es wäre gut, wenn man pro binary festlegen kann, wie breit Arrays sind (Native, 32, 64). Wenn es nicht passt werfen wir zur Compilezeit schon.
>
> Zum markup: das sollte generell Einheiten können. Da Einheiten keine namespaces haben, würde es ja reichen, sie einfach 1:1 durchzureichen. Eine prüfung, ob die zugewiesen werden kann, wäre aber trotzdem echön

Stand: Arrays: gebaut (siehe die Frage unten). Markup: umgesetzt ([Werte mit Einheit](ui/markup.md)): Die Zahl geht mit ihrer Einheit 1:1 ins erzeugte Skript; was nicht zum Member passt, ist `E8050` an seiner Stelle in der
Datei, im Build und in `forge serve`. Member vom Typ `any` nehmen einfache Werte, `[MarkupUnit "ms"]` sagt ihre Einheit. `HoverDelay`, `DragExpandDelay` und `Root.IdleRest` nehmen Zeitwerte, eine `TimeSpan` oder Millisekunden.

**Frage** (27.12.2026): Soll ich breite Arrays nach dem Entwurf [ARRAY_WIDTH](spec/ARRAY_WIDTH.md) bauen (mit allen Empfehlungen aus dessen Abschnitt 11)?
**Antwort des Besitzers, 27.12.2026** (wörtlich): **"Ja, bau die breiten Arrays nach dem Entwurf"**

Stand: gebaut ([SPEC 8.2.3](spec/SPEC.md#823-width-of-arrays-arraywidth), [Lange Arrays](language/07-arrays-and-lists.md#long-arrays-in-a-program-with-a-narrow-int)): `#arraywidth native|32|64`, `arrayWidth` im Projekt und im Ziel, `--array-width`;
ohne Angabe gilt überall `native`. Ein Array, das zu lang ist, ist `TC071` beim Übersetzen oder die `OutOfMemoryException`. Eine breite Zahl, die über `any` oder aus einem Package in ein `int` kommt, wird geprüft statt geschnitten.
Längen über 2147483647 (Schritt 9) gibt es weiter in keinem Programm.

**Frage** (27.12.2026): Farben passen bei `#intwidth 16` nicht in ein `int`. Soll `ui` dort schon beim Übersetzen melden, dass es ein `int` mit 32 Bit braucht? (Die Alternative war: Farben überall `int[32]`, ein großer Umbau.)
**Antwort des Besitzers, 27.12.2026** (wörtlich): **"Farben überall int[32] wäre meiner Meinung nach korrekt."**

Stand: umgesetzt. Offen war vorher, ob ein Hex-Literal mit höchstens 32 Bit in ein `int[32]` als Bitmuster passt - sonst wäre `new SolidBrush(0xFF202020)` in jedem Programm ein Fehler gewesen.

**Frage dazu** (27.12.2026): Soll ein Hex-Literal bis 32 Bit in ein `int[32]` als Bitmuster passen?
**Der Besitzer, 27.12.2026** (wörtlich): **"In anderen Fällen müsste es einen Buildfehler geben. Es passt ja nicht. Oder schneidet die UI still? Das ist auch ok, wenn es einheitlich so definiert ist oder wird."**

Nachgesehen: `graphics` nimmt heute still die unteren 32 Bit (`new SolidBrush(0x55FF102030).Color` ist `0xFF102030`). Vorschlag für eine einheitliche Regel: Hex- und Binär-Literale sind Bitmuster und passen in
jedes `int[N]`, wenn ihre Bits hineinpassen; alles andere, was nicht passt, bleibt ein Fehler beim Übersetzen.

**Antwort des Besitzers, 27.12.2026** (wörtlich): **"Achsooooo. Nein, Bitmuster sind immer raw. Also sollen es sein. Und alle binären operationen genauso. Ich denke, das sollte alle unklarheiten wegräumen, oder?"**

Stand: umgesetzt in der Sprache ([SPEC 1.1a](spec/SPEC.md)); Farben sind überall `int[32]` ([Farben](graphics/README.md#colours)), auch bei `#intwidth 16` zeichnet `ui` richtig. Gelesen als: Hex- und Binär-Literale sind Bitmuster und passen, wenn ihre Bits passen; `&`, `|`, `#`, `~`, `<<`, `>>>`, ihre Zuweisungen und `==`/`!=` mit einem
solchen Literal arbeiten auf den rohen Bits in der Breite ihrer Operanden; sind sie verschieden breit, werden die fehlenden oberen Bits des schmaleren 0. `>>` schiebt weiter mit Vorzeichen (`-8 >> 1` ist -4), roh schiebt `>>>`. Ein `byte` bleibt eine Zahl ohne Vorzeichen, sonst verlöre
`daten[i] << 8` seine Bits. Die Breite kommt aus dem deklarierten Typ: Hinter einem `any` weiß die Laufzeit von `int[8]`, `int[16]` und `int[32]` nichts, dort zählt die Breite des Programms.

**Frage** (27.12.2026): Soll `>>` weiter mit Vorzeichen schieben, während `>>>` roh schiebt?
**Antwort des Besitzers, 27.12.2026** (wörtlich): **"In allen anderen üblichen Sprachen ist ">>" auch roh, oder? Ich fände das deutlich sinniger, da "<<" und ">>" in ihrer funktion sehr gebräuchlich sind. Wenn meine annahme richtig ist, sollten wir lieber ">>>" und "<<<" nutzen, um das vorzeichen dabei zu halten"**

Stand: Die Annahme trifft nicht zu: In C, C++, C#, Java, JavaScript, Python, Go, Rust und Swift behält `>>` bei Zahlen mit Vorzeichen das Vorzeichen; C#, Java und JavaScript haben `>>>` für das rohe Schieben, wie fire.
Es bleibt darum, wie es ist.
**Dazu, 27.12.2026** (wörtlich): **"Dann lass >> so wie es ist"**

## Automation: Publish- und Build-Skripte, Build-Actions, Installer, Simulations-Ausgabe (27.12.2026)

**Der Besitzer, 27.12.2026** (wörtlich):

> Hier sind meine Punkte zu den Publish-Skripten:
>
> **AUTOMATION KONZEPT**
>
>
>
> **Publishing**
>
>
>
> * Skripte kommen statt in einen unterordner "publish" in den Ordner "automation" (automation/publish.fire ist der standard)
> * Es gibt auch build-scripts (automation/build.fire ist der standard)
> * Projekte bekommen eine eigenschaft "Tag", um bestimmte zwecke zu kennzeichnen. Das ist einfach ein string.
>
>
>
> **FileType / BuildAction**
>
> Für diese Änderung müssen wir wahrscheinlich die einzelnen Dateien zum Projekt hinzufügen bzw synchronisieren. Nicht nur mit include/exclude arbeiten.
>
>
>
> * Haben wir bei Ordnern und Dateien im Projekt schon eine Build-Action-Eigenschaft, die definiert, wie dateien und ordner behandelt werden sollen? Wir brauchen folgende:
>
> * "Asset" an einer Datei oder Ordner zeigt an, dass er/sie als Asset kopiert werden soll, statt gebaut zu werden.
> * "Ignore" brauchen wir auch. Ist wie Asset, nur ohne Kopie in den Output.
> * "Automation" kommt noch dazu. Damit definierte Klassen werden für die Publish- und Build-scripts mitgezogen. Die Standarddateien definieren nur den Einstiegspunkt. Das können auch fxml sein. Nur biscuits brauchen wir wohl nicht.
> * "Build" bekommen alle baubaren Dateien (fire, fxml, biscuits, usw)
> * "Native" bekommt der Native Code unter native/
>
>
>
> * Dateien in den Ordnern bekommen automatisch seine BuildAction, wenn der Dateityp passt. Sonst Ignore:
>
>   * Projekt und Solution selbst haben "Build" -> enthaltene baubare erhalten Build, sonst ignore. Ordner automatisch build
>   * "native/" im Projekt hat von vorn herein automatisch "Native".
>   * "automation/" analog dazu "Automation".
>   * "out/" und "pub/" analog "Ignore"
>   * \-
>   * Wird eine Datei in einen Ordner im Projekt verschoben oder kopiert, und die Build-Action ist \*nicht\* "Ignore" oder "Asset", dann wird die Action des überordners übernommen. Kopiert man Code in einen Ignore-Ordner, würde dieser somit automatisch exkludiert.
>
>
>
> **Scripting-Strukturen im Groben**
>
>
>
> * Namespace Automation
>
>   * Enum Source
>
>     * Artifact (oder besserer name für die reine exe/elf/bin)
>     * Libraries
>     * AllBinaries
>     * Assets
>     * Everything
>   * Enum CleanTarget
>
>     * Build
>     * Publish
>   * Klasse Project
>
>     * Build (mit Parametern zum Build, zb optionaler outputpfad)
>     * Publish (natürlich auch anpassbar)
>     * Copy (nimmt enum source und zielpfad. Zielpfad ist absolut oder relativ zum arbeitsschritt (buildpfad oder pub-pfad). Optional nicht-rekursiv, optional nach name/erweiterung oder attribut gefiltert
>     * Dasselbe Copy mit string source, relativ oder absolut wie auch das ziel
>     * Clean (nimmt CleanTarget)
>     * Delete (nimmt Ordner und Dateien, optional nicht-rekursiv, nach name/erweiterung oder attribut gefiltert)
>     * Metadaten
>     * Pfade
>   * Klasse Solution
>
>     * List<Project> Projects
>     * Project Current
>     * Build (stößt den build bzw die scripts der projekte an, wie es auch ohne script in der solution geschehen würde)
>     * Publish (analog zum Build)
>     * Soll genauso build und publish scripts haben. Die liegen auch unter automation
>
>
>
> **Installer**
>
>
>
> Da ein ordentliches Update mit InnoSetup schwierig und undurchsichtig wird, würde ich gerne einen eigenen Installer haben. Den gibt es als ProjectTemplate auch für den User, da er in seiner Template-Version universal einsetzbar ist. Wir brauchen nur kleine Anpassungen für das Update, um die Toolchains nicht zu löschen und evtl andere Dinge zu behalten.
>
>
>
> Das Installer-Projekt (auch das Template) bekommen das Tag "installer", das Uninstaller-Projekt (auch das Template) analog dazu "uninstaller". Vielleicht schreiben wir zu den Tags in den Projekten einen kleinen Hinweistext, der die beiden Standard-Tags beschreibt.
>
> Sie werden von dem Standard-Publish-Script und vom impliziten Publish automatisch erkannt und gebaut. Das Buildscript vom Installer muss sich vorher den Standard-Publish-Ordner der Solution holen, sie Packen und als Ressource einbinden.
>
>
>
> Beide Programme sollen als Assistent aufgebaut sein. Die Oberflächen sind in fxml. Der Code soll vorzeigbar und gut kommentiert sein. Das gilt auch für alle Standard-scripts, die hinzugefügt werden \*können\*, oder bei templates (der installer zb) dabei sind.
>
>
>
> Betriebssystem-APIs sollten wir in einem gemeinsamen Paket kapseln (registrieren von Typen, anlegen von Verknüpfungen, zielpfade finden, usw. Sodass den installer nicht interessieren muss, auf welchem system wir sind.
>
>
>
> **Sim-Output**
>
>
>
> biscuits können zukünftig in die Simulation/das Debugging eingebunden werden. Ausgaben auf simulierten gpio pins können in eigens zur Simulation angelegte Biscuits weitergeleitet werden. (Ordner automation bzw BuildAction)
>
> Man kann also praktisch inputs und outputs auf bits des gpio-sim-geräts mappen. Andersrum - also vom gerät im devicemanager aus kann man sie auch mappen bzw das mapping aufheben.
>
> Das ist vorerst nur zum lokalen Debugging gedacht. Wenn wir das irgendwann können, vielleicht lokal in QEMU. Das muss nicht auf devices funktionieren, wo wir dann alles über vergleichsweise unzuverlässige kanäle tunneln müssten.
>
>
>
> Dazu gibts ein neues Simulation-Output-Panel. Das ist ein Panel, das wie ein Canvas oder Schaltung verschiebbare und teilweise vergrößerbare elemente enthalten kann. Vielleicht nehmen wir auch einfach ein canvas und bauen eine möglichkeit zum mapping. Aber ich fürchte das wird zu wuselig. Arbeite den Punkt gerne noch aus.
>
> Wichtig ist bei dem Output-Panel oder Canvas:
>
> * einzelne geräte können dahin verlinkt werden (erstellt dann ein objekt, das wahlweise den status oder einen kleinen log mit den letzten nachrichten anzeigt)
> * Bestimmte Schaltungselemente können auch verlinkt werden:
>
>   * schalter und taster (müssen wir glaube ich noch bauen)
>
>     * Rendering ist nicht wie in der schaltung, sondern an einen echten schalter oder taster angelehnt
>   * potentiometer
>
>     * Wird wie ein rundes poti gerendert
>   * oszilloskope
>   * multimeter
>   * lampen
>   * leds
>   * 7-segment
> * Wenn vorhanden, wird er zur laufzeit automatisch angezeigt (also im debugging)

**Ergänzung des Besitzers, 27.12.2026** (wörtlich; zu: Dateien einzeln eintragen oder nur Abweichungen, Namen der Ordner, Skripte fremder Projekte, Bauteile):

> Nur Abweichungen vom Ordner bzw den Standardeinstellungen zu speicher ist für mich absolut legitim. Wenn wir doch alles speichern, würde ich das (neu-)einlesen des projekts immer mit einem sync verbinden, der nach dem aktuellen verhalten arbeitet.
>
> Als ordner lass uns folgende etablieren, damit es übersichtlich bleibt:
>
> * out/debug: build mit f5
> * out/natives-debug: die natives für den f5-bau
> * obj/debug: objs für den f5 bau
> * out/$arch$: build für das target
> * out/natives-$arch$: natives für das target
> * obj/$arch$: objs für das target
> * pub/$arch$: publish für das target
>
>
> Das müssen wir uns tatsächlich merken und warnen, dass der herausgeber nicht bekannt ist. außerdem dürfen scripts keine admin-rechte verlangen. Vielleicht bauen wir einen sicheren rahmen, dessen verlassen man absegnen muss. bspw netzwerk, ordner außerhalb des projekts schreiben/löschen
>
> Ja bitte gleiche ab, was wir an mehr oder weniger visuellen bauteilen haben, deren einbindung sinnvoll ist

**Zur Action `win32Resource`, 27.12.2026** (wörtlich): **"Für die Win32-Ressource müssten wir dann noch einen typ reinbauen, oder über "Build" abfrühstücken. Letzteres wäre auch ok, da es da eigentlich kein missverständnis geben sollte. dann müssen wir nur die regeln so anpassen, dass die res "Build" bekommen"**

Stand: Entwurf der Simulations-Ausgabe: [SIM_OUTPUT](spec/SIM_OUTPUT.md), wartet auf den Besitzer. Entwurf für Skripte, Build-Actions und Installer: [AUTOMATION](spec/AUTOMATION.md), wartet auch.

**Antwort des Besitzers auf den Entwurf der Simulations-Ausgabe, 27.12.2026** (wörtlich; 2 bis 4 zu dessen Festlegungen: 2 "LED/Taster anschließen" direkt an einem Pin, 3 das Panel auch beim Start ohne
Debugger zeigen, 4 zuerst Tastenfeld, Textanzeige, Motor und Servo):

> 2: Es wäre richtig geil, wenn wir dabei pullups und pulldowns berücksichtigen. Manche pins haben feste, aber oft werden sie durch den code definiert und entsprechend verbunden. Das sollte das gpiosim dann auch können.
> 3: Sollte eigentlich nicht, da es ja nur im debugging verbunden ist, oder?
> 4: Danke!
>
> Deine Vorschläge und Entwürfe sind top! Aber können wir das panel bitte zu den Dokumenten-Tabs hinzufügen? Dann holen wir den tab einfach nach vorn, wenn das debugging aktiv ist und er existiert.

Stand: Der Entwurf SIM_OUTPUT wird mit seinen Empfehlungen gebaut, mit diesen Änderungen: Pull-ups und Pull-downs (feste und die des Codes) gehören zum Modell der Pins in `gpiosim`; nur beim Debuggen verbunden und
gezeigt, nicht beim Start ohne Debugger; die Simulation ist ein Dokument-Tab, kein Panel. Umgesetzt: Stufe S1, die Objekte (`UI.CircuitFace`), S2, das Dokument `.fsim` in spark, und S3, die Pins des
Programms im Debugger treiben die Schaltungen, mit Pulls und Open-Drain, und S4, das Programm hört die Schaltung: Taster, Regler am Wandler, offene Eingänge, und S5, dasselbe für native Debug-Builds, und S6, die Instrumente, und S7, die Busse I2C und SPI ([SIM_OUTPUT](spec/SIM_OUTPUT.md#8-bauplan)).

**Antwort des Besitzers auf die vier Fragen des Entwurfs AUTOMATION, 27.12.2026** (wörtlich; der letzte Absatz gehört zur Simulation):

> Die vier fragen:
> 1: Von mir aus ja. Die objs sollten wir auch pro buildtyp cachen
> 2: Das wäre klasse.
> 3: Genau. Am besten erkennt er, dass das blob fehlt, und geht in einen testmodus.
> 4: Das wäre auch wirklich schön.
>
> Zum tab bei haltepunkten: Sofern der user das panel nicht aus den tabs rausgezogen und anders positioniert hat, kommt der code nach vorn und der tab wird ignoriert. bei pause hält er sowieso an

Stand: Der Entwurf AUTOMATION wird mit seinen Empfehlungen gebaut; die Objektdateien liegen in `obj/` je Buildtyp getrennt; der Installer erkennt selbst, dass die Nutzlast fehlt, und läuft dann im Testmodus.
Stufe 1 (Build-Actions in forge, `forge migrate`) und Stufe 2 (Ordner `out/`, `obj/`, `pub/`) sind gebaut. Simulation: Am Haltepunkt kommt der Code nach vorn, außer der Tab der Simulation steht woanders.

## Sechs offene Punkte und große Arrays (27.12.2026)

**Fragen** (27.12.2026): 1. Soll eine einzelne Datei ohne Projekt auch nach `out/` gebaut werden statt nach `bin/`? 2. Soll der Explorer die Dateien neben den Projekten einer Solution zeigen (`LICENSE`, `docs/`,
später `automation/`)? 3. `byte` rechnet bei Bitoperationen weiter in der Breite des Programms - so lassen? 4. `b & 0xFF` eines `int[8]` ergibt weiter die Zahl ohne Vorzeichen - so lassen? 5. `trust u` kann
`undefined` liefern, obwohl der Typ `defined` ist - so lassen? 6. `docs/tools/spark-parity.md` löschen? Dazu: Arrays über 2 Milliarden Elemente zurückstellen?

**Antwort des Besitzers, 27.12.2026** (wörtlich):

> 1: Ja, auf jeden Fall.
> 2: Ja, wir gehen davon aus, dass alles in den solution ordnern auch zu der solution gehört. nur den out blenden wir aus, oder mappen doppelklick auf "out" auf explorer öffnen
> 3: Ja ist ok
> 4: Wie behandeln wir so eine zahl?
> 5: Ja, das ist dann Problem des Entwicklers. Wenn es absehbar ist, sollten wir aber warnen
> 6: Jep, der kann weg.
>
> Die großen Arrays werden auf jeden Fall ein Punkt. Mit arraywidth 64 sollten wir deutlich über die 2mrd drüber kommen. Selbst 48 bit wäre schon extrem. Wenn wir da für die zukunft gerüstet sind, und es direkt voll machen, habe ich da aber nix gegen

Stand: alle erledigt (2: Der Explorer zeigt alles; `out` und `pub` sind ein blasser Eintrag, Doppelklick öffnet den Ordner im Dateimanager). Die Längen haben 64 Bit
([ARRAY_WIDTH 9.1](spec/ARRAY_WIDTH.md#91-längen-in-64-bit)): Ein Array geht auf einem 64-Bit-System bis 2^48-1 Elemente.

**Umgesetzt** (27.12.2026), 5 (ersetzt am 29.12.2026: `trust` prüft und wirft, siehe unten): `trust x` bleibt, wie es ist; wo `x` an der Stelle sicher `undefined` ist (nie ein Wert, zuletzt `undefined`, im Zweig von `x == undefined`), warnt `TC073` ([SPEC 8.10b](spec/SPEC.md)).

Zu 4, auf die Erklärung (eine Maske so breit wie die Zahl ergibt die Bits als Zahl ohne Vorzeichen, in einem breiteren `int`), 27.12.2026 (wörtlich): **"Das heißt, dass dann ein int größerer breite nötig ist? Wäre ja
immerhin straight forward. Passiert das dann auch bei 0xFFFF und 0xFFFFFFFF?"** Stand: bleibt so; `0xFFFF` eines `int[16]` und `0xFFFFFFFF` eines `int[32]` verhalten sich genauso (auch in Programmen mit 16 und 32 Bit).

**Frage** (27.12.2026): Soll `forge migrate` Variablen, die nur als Farbe dienen, auf `int[32]` umstellen? Dazu der Besitzer (wörtlich): **"Ich überlege mir gerade ob der cut-cast da vielleicht raw kopieren sollte, sodass
c$int[32] in dem fall ok ist. Was denkst du dazu? Eine migration brauchen wir glaube ich nicht, wenn es nicht für unsere projekte gebraucht wird"** Stand: keine Migration. `$` kopiert die unteren Bits roh, das tut es schon:
`c$int[32]` einer Farbe in einem breiteren `int` ist genau diese Farbe. Die Fehlermeldung soll `int[32] c` und `c$int[32]` nennen, nicht `c!int[32]`.

**Der Besitzer zur Reihenfolge im Explorer, 27.12.2026** (wörtlich): **"Eine Sache habe ich noch: Die speziellen ordner wie automation, native, notes, out, pub usw. sollten die ersten elemente in projekt und solution
darstellen. Einzig Referenzen würde ich als element davor aufführen"** Stand: erledigt. Reihenfolge: `automation`, `native`, `notes`, `templates`, `testing`, `out`, `pub`, jeweils mit eigenem Symbol; am Projekt nach den Referenzen, an der Solution vor den Solution-Ordnern und Projekten.

**Frage** (27.12.2026): Auf einem Linux-Desktop ohne die Einstellungen von GNOME oder KDE (Xfce, Sway) zeichnen Programme in der Bitmap-Schrift der Konsole, auch wenn Noto Sans oder DejaVu Sans installiert ist. Stattdessen
die erste installierte normale Schrift nehmen? **Antwort des Besitzers, 27.12.2026** (wörtlich): **"Ja, nimm die erste installierte normale Schrift"** Stand: erledigt. Zuerst die Schrift, die fontconfig `sans-serif`
nennt (`fc-match`), dann die erste installierte einer Liste (Noto Sans, DejaVu Sans, Liberation Sans, ...); fett nimmt wie bisher die fette Schrift der Familie; der Name einer Familie ergibt ihren normalen Schnitt (vorher die erste Datei im Ordner, bei Inter
den fetten). Code nimmt eine installierte Schrift fester Breite. Die Bitmap-Schrift
bleibt nur, wo keine davon installiert ist, und mit `FIRE_SYSTEM_THEME=off` (die Tests). ([windows.md](ui/windows.md))

**Frage** (28.12.2026): Soll das Netzteil der Simulation später eine einstellbare Strombegrenzung bekommen, wie echte Labornetzteile? **Antwort des Besitzers, 28.12.2026** (wörtlich): **"Strombegrenzung einbauen"**
Stand: beauftragt, als eigener Schritt nach den Bussen (Stufe S7 in [SIM_OUTPUT](spec/SIM_OUTPUT.md)). Umgesetzt (28.12.2026): `VoltageSource.CurrentLimit`, `limit` im Schaltplan, Schalter V/A und die Lichter CV und CC am Netzteil.

Frage: Soll die Strombegrenzung auch für Strom gelten, der ins Netzteil zurückfließt (etwa von einem Akku mit höherer Spannung)? Zur Wahl standen "In beide Richtungen" und "Rückstrom sperren".
**Antwort des Besitzers, 28.12.2026** (wörtlich): **"Rückstrom sperren"**
Stand: umgesetzt (28.12.2026, [Bild](images/circuit-supplies-light.png)). Es gilt für Gleichspannungsquellen mit einer Strombegrenzung; Sinus- und andere Wechselquellen brauchen beide Richtungen, und eine Quelle ohne Begrenzung bleibt die ideale Quelle von bisher.

**Frage** (28.12.2026): Soll der Gleichschritt gebaut werden (Stufe S9: beim Lesen eines verbundenen Pins wartet das Programm im Debugger, bis die Schaltung zur selben Zeit angekommen ist), damit übliche Tastenfeld-Bibliotheken gehen?
**Antwort des Besitzers, 28.12.2026** (wörtlich): **"Der Gleichschritt sollte hochstens über einen extra Button oder menüeintrag aktivierbar sein."**
Stand: umgesetzt (28.12.2026, [Bild](images/spark-simulation-lockstep-light.png)): ein Knopf neben "Stop with the Program", nur sichtbar mit Verbindungen, Vorgabe aus; spark merkt sich die Wahl für alle Simulationen. Aus kostet er nichts, an wartet das Programm höchstens 250 ms je Lesen.

**Der Besitzer zu den Installer-Templates, 28.12.2026** (wörtlich): **"Kannst du parallel schonmal die installer-templates fertig machen? Die Oberflächen sollen wie gesagt in fxml sein"** Stand: beauftragt, die Stufen 8 bis 11
aus [AUTOMATION](spec/AUTOMATION.md#8-bauplan) laufen nebeneinander; die Bilder aller Seiten gehen zuerst an den Besitzer.
Umgesetzt (28.12.2026): Stufe 8, die Nutzlast - `Script.Pack`, die Rechte in Zip und Tar, Tar schreiben, `BuildOptions.Resources`, `Resource.Find` und `Resource.Open`, große Ressourcen ohne Feld in C.

**Antwort des Besitzers zu den Bildern der Seiten, 28.12.2026** (wörtlich): **"Aussehen passt"** Stand: Die Templates sind fertig (Stufe 11), und aus ihnen ist der Installer von fire selbst gebaut (Stufe 12, `tools/setup`); `setup-fire.iss` und `update.cmd` bleiben, bis er auf einem echten Windows gelaufen ist.

**Fragen** (28.12.2026): 1. Dürfen Geheimnisse unter Linux ohne Schlüsselbund unverschlüsselt gespeichert werden, mit deutlichem Hinweis im Dialog? 2. Zwei Builds im selben Monat heißen beide `alpha-2612`, der zweite erscheint
im Installer als Reparatur. Soll er eine Build-Nummer bekommen, also `alpha-2612.2`? **Antwort des Besitzers, 28.12.2026** (wörtlich): **"Ja, mit Hinweis sollte ok sein. Der zweite Build bekommt eine Buildnummer, genau."**
Umgesetzt (28.12.2026): 1: Der Dialog von spark und die Frage von forge sagen es, bevor man das Geheimnis eingibt; nimmt ein Schlüsselbund es wider Erwarten nicht an, speichert spark nichts und zeigt erst den Hinweis
([automation.md](tools/automation.md#secrets)). 2: `forge run tools/version.fire -- next` setzt die nächste Version an allen Stellen ([BUILDING](BUILDING.md#the-installer)).

**Der Besitzer zu alten Installationen, 28.12.2026** (wörtlich): **"Wie ist das eigentlich mit alten c#-spark installationen? Werden die alten ordner und dateien erkannt und entfernt? Also die ganzen dlls und co im
programmverzeichnis"** Stand: Erkannt wird die Installation (dieselbe AppId), ihre .NET-Dateien blieben bisher liegen. Umgesetzt: gelöscht wird genau, was ihre
`.deps.json` nennen (252 MB werden 21 MB); danach geänderte Dateien und `Help`, `PackageSource`, `PackageTemplates` kommen nach `.install/changed`, eigene Dateien bleiben ([platform](packages/platform.md)).

**Der Besitzer zur Eingabeaufforderung, 28.12.2026** (wörtlich): **"Da fällt mir noch eine kleinigkeit ein: möchte ich forge unter windows in jeder prompt nutzen können, brauche ich den spark-Pfad im PATH. Folgende Idee:
Der Installer legt eine forge command prompt analog zu der VS Developer Command Prompt an. Die Startet cmd mit den entsprechenden Pfaden, aber im gegensatz zu vs mit user/spark als arbeitsverzeichnis. Sie ist auch im
neue-konsole-menü vom windows terminal aufgeführt. Optional kann das spark-verzeichnis im path eingetragen werden."** Stand: umgesetzt. Der Ordner ist der, den spark für neue Projekte vorschlägt (`<Benutzer>\spark`); der
Eintrag in PATH ist eine Option des Installers, Vorgabe aus ([forge](tools/forge.md#calling-forge-in-a-terminal)). Geprüft unter Wine, das Menü von Windows Terminal noch auf keinem echten Windows.

**Der Besitzer zu den eingebauten Schriften, 28.12.2026** (wörtlich): **"Ich mag die 23-pixel ibm-schrift nicht. Sie sticht sich einfach mit dem normalen font. Folgende idee: Wir werfen sie raus und skalieren da wieder die
anderen schriften. Dafür nehmen wir eine schrift rein, die zumindest den kyrillischen satz hat. Vielleicht noch eine mit wilderen latin-chars, um polnisch, türkisch und sowas *grob* zu unterstützen."**
Stand: umgesetzt ([Schriften](graphics/fonts.md)). Eine neue Schrift ist nicht nötig: 8x8, 8x14 und 8x16 gibt es im selben Paket von VileR als "Plus" mit 781 gemeinsamen Zeichen (Latein mit Polnisch, Türkisch, Tschechisch, Ungarisch und Rumänisch, dazu Kyrillisch
und Griechisch) im selben Stil. 12x23 fällt weg; kleine Boards behalten die 256 Zeichen.

**Frage** (28.12.2026): Sollen ß, Ä, Ö und die griechischen Buchstaben, die es schon in den 256 alten Zeichen gab, auf großen Rechnern die Formen der Plus-Schriften bekommen (das ß in 8x14 sieht sonst wie ein β aus)?
**Antwort des Besitzers, 28.12.2026** (wörtlich): **"Ja nimm das bitte auch die plus formen"** Stand: umgesetzt. Kleine Boards behalten die alten Formen, ebenso die mathematischen
Zeichen mit eigener Nummer (∑, das Ohm-Zeichen U+2126, ∈, µ) ([Schriften](graphics/fonts.md)).

**Fragen** (28.12.2026): Soll `x.OnClick = f` ein Lambda aus einer Variablen des Aufrufers weiter von selbst übernehmen, oder schreibt man dort `take f`? **Antwort des Besitzers, 28.12.2026** (wörtlich): **"5: Lässt sich das
schnell ändern? take f wäre mMn angemessen. Wer die lambda in einer local hält, muss sich auch gedanken um den rest machen."** Stand: umgesetzt ([Lambdas](language/12-lambdas.md#a-lambda-has-an-owner)). Setter und Methoden, die ein Lambda behalten, nehmen es mit `try take`: ein
frisches Lambda und `take f` gehen über, `f` allein bleibt beim Aufrufer ([ROADMAP 28](ROADMAP.md)).

**Der Besitzer zur Reihenfolge, 28.12.2026** (wörtlich): **"Wenn schriften und installer durch sind (und evtl 5 & 7), kannst du gerne mit den kleinen lücken weiter machen. Schicke mir nur, welcher commit den angesprochenen
stand hat, damit ich den releasen kann."**

**Frage** (28.12.2026): Soll der Compiler falsche Werte in Arrays auch hinter `any` erkennen (`any x = zahlen; x[0] = "Text"`)? **Antwort des Besitzers, 28.12.2026** (wörtlich): **"Die any-Prüfung bei Arrays können wir im
Prinzip erstmal weglassen. Das ist die krux bei any."** Stand: wird nicht gebaut; der Fehler kommt zur Laufzeit.

**Vorschlag zum langsamen Bau unter Windows** (28.12.2026): 1. große Bibliotheken auch als DLL in Einheiten teilen, 2. die Zahl der Compiler nach dem freien Speicher richten, 3. messen, was danach am längsten dauert.
**Antwort des Besitzers, 28.12.2026** (wörtlich): **"Ja, die drei Punkte zum Windows-Bau können wir im Anschluss gerne so umsetzen. Halte das erstmal so fest."** Stand: 1 und 2 umgesetzt, 3 gemessen
([NATIVE_SPLIT.md](spec/NATIVE_SPLIT.md#was-es-bringt-und-kostet)); was dabei als Nächstes auffiel, steht in [ROADMAP 9](ROADMAP.md).

**Der Besitzer zur Ausgabe eines Baus, 28.12.2026** (wörtlich): **"Außerdem würde ich gerne für später festhalten, dass der build einen besseren status melden soll. mich interessieren die prompts nicht, mit denen gcc
gestartet wird, aber ich fände cool, wenn ich einen status bekommen.. so wie Building 5/40: ui.whatever.pkg"** Stand: erst festgehalten für
später, dann am selben Tag beauftragt (wörtlich): **"Sonst lass parallel noch eben den build status erledigen. vielleicht wird der ja rechtzeitig fertig"** Umgesetzt: `forge build` und `publish` schreiben je Modul eine Zeile
(`Building 5/40: ui.docking`); die Befehlszeilen und alle Meldungen der Compiler zeigt `--verbose`. Scheitert ein Bau, stehen im Log nur die Fehler, ohne die Warnungen des erzeugten C ([forge](tools/forge.md)).

**Frage** (28.12.2026): Soll `f is alive` (und `Handler.Alive(f)`) bei einem zerstörten Lambda `false` sagen? Heute sagt es `true`, und ein Programm kann nicht prüfen, ob ein Lambda lebt, auf das es nur verweist.
**Antwort des Besitzers, 28.12.2026** (wörtlich): **"Ja, false sagen"** Der Besitzer am selben Tag (wörtlich): **"Sollten noch
kleinigkeiten auftreten, nehm bitte auch die lambda is alive-lücke mit"** Stand: umgesetzt, in der VM und nativ ([Ownership](language/13-ownership.md#is-alive)).

**Vorschlag zu `resume` nach einem Fehler der Laufzeit** (28.12.2026): statt an der einzelnen Operation `undefined` oder den Standardwert einzusetzen und weiterzurechnen, wird die ganze Anweisung übersprungen.
Anlass: hinter jeder Operation, die werfen kann, steht im nativen Code eine Stelle für `resume` (im Paket `platform` 11.215, fast die Hälfte der C-Zeilen; nur 94 davon gehören zu einem `throw`).
Der Besitzer dazu (wörtlich): **"Die stellen brauchen wir im grunde doch nur hinter throws, weil nur da resumed werden kann. und wenn bei arithmetischen operationen fehler auftreten. wobei da die frage wäre, ob wir im zweifel
nicht die ganze anweisung überspringen."** Vorgeschlagene Regel:

| Anweisung | Nach dem `resume` |
|---|---|
| `print("x: " + b.N)` | wird nicht ausgeführt |
| `x = a + b.N` | `x` behält seinen Wert (wie bisher) |
| `var x = b.N` | `x` ist `undefined`, bei `defined` der Standardwert (wie bisher) |
| `if (b.N > 3) { … } else { … }` | beide Zweige werden übersprungen |
| `while (b.N > 3) { … }` | die Schleife endet |
| `return b.N` | gibt `undefined` zurück; bei `defined` ohne Standardwert wird noch einmal geworfen (wie bisher) |

**Antwort des Besitzers, 28.12.2026** (wörtlich): **"Wenn ein return-value wiederum in einer einfachen anweisung landen würde, könnten wir sie auch im ganzen überspringen. Aber der einfachheit wegen würde ich mich auch auf das
beschriebene verhalten einlassen. Dann lass uns in zukunft die ganze anweisung überspringen"** Also: die Regel der Tabelle; die Anweisung des Aufrufers läuft mit dem `undefined` der Methode weiter. Ersetzt für Fehler der Laufzeit den Teil
"setzen wir dann undefined oder Default wert" der Festlegung vom 27.12.2026; für `throw` ändert sich nichts. Stand: umgesetzt, in der VM und nativ (SPEC 7.5).
Nach derselben Regel festgelegt: `do`/`while` und `for` enden, wenn ihre Bedingung scheitert, erster Teil und Schritt eines `for` sind eigene Anweisungen; `foreach` läuft nicht oder endet; bei `switch` (auch bei einem `case`-Wert) und
`with` wird das Ganze übersprungen; ein Lambda aus einem Ausdruck verhält sich wie `return`; ein Argument von `: base(...)` bekommt `undefined` oder den Standardwert, denn der Konstruktor der Basisklasse muss laufen.

**Frage** (28.12.2026): Sollen als Nächstes die gesammelten kleinen Lücken geschlossen werden?
**Antwort des Besitzers, 28.12.2026** (wörtlich): **"Mache das gerne"** Stand: umgesetzt. (1) `DateTime - x == 1s` bleibt `false`, aber der Compiler warnt (`TC043`, ein Objekt gegen eine Zahl, einen `bool` oder einen Text).
(2) Fehler in `$"{…}"` nennen ihre Zeile. (3) Ein Skript mit zu viel Code außerhalb seiner Klassen bekommt eine eigene Meldung; von selbst aufgeteilt wird es nicht. (4) Die Projekteigenschaften in spark zeigen Build- und
Publish-Skript. (5) `new Resource(…)` in einem Plugin ist die Datei des Plugins ([PLUGINS](spec/PLUGINS.md)). (6) `FIRE_OBJECT_STORE` hat eine Größengrenze ([testing](tools/testing.md)). (7) Falstads 7-Segment-Anzeigen mit
gemeinsamer Kathode oder Anode werden importiert, der SSD1306 bewegt sein Bild von selbst ([circuits](circuits/README.md)).

**Frage** (29.12.2026): Soll der native Code die Typen der Prüfung auch in Libraries und in Programmen mit `resume` nutzen, und soll er die Felder einer bekannten Klasse auch neben Threads und in Libraries direkt lesen?
**Antwort des Besitzers, 29.12.2026** (wörtlich): **"Beides einbauen"** Stand: umgesetzt, gemessen in [TYPED_CODEGEN](spec/TYPED_CODEGEN.md#was-gebaut-ist-paket-b). Direkt geschrieben werden dort nur Zahlen und `bool`, bei allem
anderen wurde der Code größer. Dabei behoben: ein `defined`-Feld, dessen erster Wert beim Anlegen geworfen hat, war nach einem `resume` `undefined` statt des ersten Werts seines Typs (SPEC 7.5; Fall 6618); ein Literal als Ergebnis einer `word`-Methode war kein `word` (6957); `new X()` in einem Namespace nahm eine gleichnamige Klasse
von außerhalb (6958). Zwei alte Lücken bei geliehenen Records (`ch.Send(r)`) hat der schnellere Code öfter getroffen, bis der Fall 2390 abstürzte: der Leser nahm einen Record in Besitz,
den sein Eigentümer gerade zerstört, und ein `foreach` über den Kanal warf außerhalb des `try`. Beide sind geschlossen.

**Frage** (29.12.2026): Soll es ein Buildfehler sein, wenn eine abgeleitete Klasse ein Feld ihrer Basisklasse mit einem anderen Typ noch einmal deklariert?
**Antwort des Besitzers, 29.12.2026** (wörtlich): **"Die doppelte Deklaration war ja bspw ein Fehler und sollte werfen, statt den build zu verändern"** Stand: umgesetzt als `TC041`, wie bei einer Property (SPEC 5.4,
Fall `types/6959`). Mit demselben Typ bleibt es erlaubt und ist dasselbe Feld (6955), so tun es auch `io`, `net`, `tls`, `usb` und `spi`; weniger zugänglich darf es nicht werden. In `ui` hatte `ViewPanel` so ein Feld (`Owner`, war ein `View` statt eines
`UI.Element`); es heißt jetzt `MarkupView`, und in spark `ToolTreeBox` (`Owner`, war ein `string`; jetzt `Extension`).

**Frage** (29.12.2026): Und private Felder, die so heißen wie ein privates Feld der Basisklasse?
**Antwort des Besitzers, 29.12.2026** (wörtlich): **"So lange wir sie unterscheiden können sind die privaten Felder mit gleichem Namen wie in der Basis OK. Da sollten wir aber warnen, dass es zu Verwirrung führt"** Stand:
umgesetzt. Es sind zwei Felder, jede Klasse benutzt ihr eigenes (bisher ein `AccessDeniedException` zur Laufzeit); der Compiler warnt mit `TC074` (SPEC 5.4, Fälle 6960 und `types/6961`). Ist nur das Feld der Basisklasse
privat, sind sie über den Namen nicht zu unterscheiden: das bleibt `TC041`.

**Frage** (29.12.2026): Soll `trust x` den Wert gleich prüfen und bei `undefined` werfen, damit `defined` danach wirklich gilt? Bis dahin war in `defined Dog k = trust d` ein `undefined` möglich.
**Antwort des Besitzers, 29.12.2026** (wörtlich): **"ja aber das ist ja total inkohärent. defined sagt dass defined nie undefined ist. […] Können wir nicht einfach nur einmal beim trust checken und da werfen? […] es geht um die sicherheit,
dass ab da an immer nur noch defined drin ist. man stelle sich vor, die funktion macht die dinge in einer gewissen reihenfolge und knallt dann mittendrin in einem halbfertigen zustand. obwohl die definition war, dass es nicht knallen
kann, da defined."** Und dazu: **"Wenn es dinge gibt, die solche sachen aufweichen, lass uns gerne drüber reden. wie dürfen in der sprache auch gerne noch dinge ändern"** Stand: umgesetzt für jeden Typ, auch für Zahlen (nativ
wurde ein `undefined` dort 0), in der VM und nativ gleich (SPEC 8.10b, Fälle 6545, 6962). Bei der Suche nach weiteren Lücken behoben: nativ fehlte die Prüfung, wenn ein sicheres `undefined` in ein Feld `T v` eines `Box<defined Dog>` ging;
eine Klasse mit zwei `defined`-Objektfeldern, von denen der Konstruktor nur eines auf jedem Weg setzt, warf immer;
und in `[["a", "b"], ["c", undefined]]` bestimmte die erste Zeile allein, dass die Elemente `defined` sind.

**Frage** (29.12.2026): Während der Konstruktor der Basisklasse läuft, ist ein `defined Dog` noch leer. Wie schließen wir das?
**Vorschlag des Besitzers, 29.12.2026** (wörtlich): **"Wie wäre die Vorgabe, dass Locals, Felder und Auto-Properties (falls wir die überhaupt schon haben), einen Initialisierer tragen müssen, wenn sie defined sind. Dann ist die Klasse ab beginn des konstruktors sicher"**
Unsere Ergänzung: (1) Pflicht für Objekte, das automatische `new Dog()` entfällt; (2) diese Initialisierer laufen vor dem Konstruktor der Basisklasse und benutzen `this` nicht; (3) Zuweisungen ganz am
Anfang des Konstruktors zählen als Initialisierer und laufen ebenfalls davor.
**Antwort des Besitzers, 29.12.2026** (wörtlich): **"Zu 2: Es wäre schön, wenn Objekte initialisierte Werte nutzen könnten, aber das können wir auch später mal nachpflegen. wichtiger ist, dass die sprache da langsam sauber wird […] Der delete-Sonderfall ist hoffentlich nicht so relevant. Die zusage ist ja streng genommen erfüllt […] Bau es dann gerne so ein. Zahlen und strings können auch weiter implizit initialisiert werden."**
Stand: umgesetzt (SPEC 8.10b, 5.8). Damit sind das `new K()` von selbst (Nachtrag 23.12.2026), die Prüfung beim Lesen und `TC069` (26.12.2026) ersetzt; verstößt eine Klasse dagegen, ist das `E4000`. Ein
`T v` in `Box<defined Dog>` folgt derselben Regel. Nach `delete d` zeigt ein `defined Dog` weiter auf ein zerstörtes Objekt (jeder Zugriff wirft die `DestroyedException`): das bleibt so.
**Offen für später:** Initialisierer von `defined`-Objekten dürfen Werte lesen, die schon gesetzt sind (`defined Dog b = new Dog(this.a.Name)`).

**Frage** (29.12.2026): Soll `trust` auf etwas, das an der Stelle sicher `undefined` ist, ein Buildfehler statt einer Warnung sein (`TC073`)? Es kann nur werfen.
**Antwort des Besitzers, 29.12.2026** (wörtlich): **"Als Fehler melden"** Stand: umgesetzt, in beiden Modi (SPEC 8.10b). Es bleibt bei dem, was sicher ist; `trust` auf etwas, das `undefined` sein kann, prüft zur Laufzeit.

**Frage** (30.12.2026): Was lässt sich an den Prüfungen und am erzeugten C-Code noch verbessern? Vorgeschlagen: (1) Methoden auch mit Threads direkt rufen, (2) kleine Funktionen ohne Halteprüfung, (3) Array-Elemente direkt schreiben,
wenn das Array nicht mit Threads geteilt ist, (4) direkte Aufrufe in Bibliotheken.
**Antwort des Besitzers, 30.12.2026** (wörtlich): **"Punkte 1 bis 4 bauen"** Stand: umgesetzt, gemessen in [TYPED_CODEGEN](spec/TYPED_CODEGEN.md#programme-mit-threads-und-bibliotheken) (Fälle 6966 und `linkage/open-methods`). Berichtigt gegenüber dem Vorschlag:
eine private Methode lässt sich in einer Bibliothek nicht ungeprüft direkt rufen, denn eine abgeleitete Klasse kann eine gleichnamige haben, und die läuft dann.

**Frage** (30.12.2026): Ruft die Basisklasse eine `protected`-Methode, die eine abgeleitete Klasse überschreibt, wirft es eine `AccessDeniedException`: geprüft wurde gegen die Klasse mit dem `override`. Unser erster Vorschlag war, immer
die oberste Deklaration zu nehmen.
**Antwort des Besitzers, 30.12.2026** (wörtlich): **"Müsste nicht der override zählen, der in der Anleitung oder möglichst nah in der Basiskette steht?"**, dazu **"Ableitung meinte ich natürlich"** und auf den angepassten Vorschlag
**"Zugriff so anpassen"** Stand: umgesetzt in VM, Generator und Reflection (SPEC 5.1.1; Fälle 6967, `types/6968`, `linkage/open-methods`). Es läuft der `override` der Ableitung, sonst der nächste in der Basiskette; rufen darf, wer die Deklaration
vom bekannten Typ aus nach oben sieht, wie der Compiler schon vorher prüfte. Bei `any` und in der Reflection zählt die Klasse des rufenden Codes. Dasselbe gilt für ein `protected`-Feld, das eine abgeleitete Klasse noch einmal deklariert.

**Frage** (30.12.2026): Mit Threads kostet das Anlegen und Zerstören von Objekten fast das Dreifache, und jedes `return` wiederholt das Aufräumen. Vorgeschlagen nach der Messung: (1) ein Vorrat für kleine Objekte je Thread,
(2) Felder im Konstruktor direkt schreiben, (3) Tabellen für die Helfer der Enums; keinen gemeinsamen Ausgang je Funktion, er brächte nur 1,8 % weniger Maschinencode.
**Antwort des Besitzers, 30.12.2026** (wörtlich): **"Alle drei bauen"** Stand: umgesetzt, gemessen in [TYPED_CODEGEN](spec/TYPED_CODEGEN.md#programme-mit-threads-und-bibliotheken) (Fälle 6969 bis 6971). Eine Abweichung bleibt bei den Enums: wirft das
`operator==` eines Objekts, das man an `Name` oder `IsDefined` gibt, und wird mit `resume` fortgesetzt, fragt das native Programm die übrigen Mitglieder nicht mehr; die VM tut es.

**Frage** (30.12.2026): Zwölf Prüfungen des erzeugten C sind mit Modulen immer rot, weil es dort anders aussieht. Vorschlag: was nur anders heißt, bekommt für Module ein eigenes Muster; was wirklich allgemeiner ist, wird dort
übersprungen und als mögliche Optimierung notiert.
**Antwort des Besitzers, 30.12.2026** (wörtlich): **"Ja, räum die 12 Fälle bitte so auf"** Stand: umgesetzt (`%one piece` und `%modules` in den `.cgen-contains`, [testing](tools/testing.md)); die Liste mit Messung steht in
[TYPED_CODEGEN](spec/TYPED_CODEGEN.md#was-module-noch-verlieren).

**Auftrag** (30.12.2026): Der ThreadSanitizer stürzte mit unseren Tasks ab.
**Der Besitzer, 30.12.2026** (wörtlich): **"Außerdem sollten wir unseren eigenen scheduler nochmal angehen, wenn der probleme bereitet. Das klang zumindest so."** Stand: Der Absturz war ein Fehler unserer Messung, der Scheduler ist
in Ordnung. Die richtige Prüfung aller Fälle mit einem fire-Thread fand aber echte Fehler neben ihm, alle behoben: Zeichenketten in einem Objekt, das an einen Aktor geht, und Lambdas in Kanälen wurden von zwei Threads ohne
Schutz gezählt (Zugriff auf freigegebenen Speicher, Fall 6972); die Liste der `probe`-Einträge hatte keine Sperre (http.pages mit mehreren Besuchern); dazu Kleinigkeiten beim Freigeben von Kanälen und beim Fenster ohne Bildschirm.

**Auftrag** (30.12.2026, zur Schaltung vorstufe2.biscuit): Die ersten beiden FFT-Scopes zeigen Geistersignale, das dritte leuchtet auf, wenn der Sweep überläuft; dazu eine Nachleuchtzeit.
**Der Besitzer, 30.12.2026** (wörtlich): **"Außerdem würde ich den scopes in den biscuits gerne eine einstellbare nachleuchtzeit spendieren. Am natürlichsten würde wahrscheinlich wirken, wenn man die alte ausgabe mit einem zeitabhängigen faktor multipliziert, der dazu führt, dass die pixel nach X (milli)sekunden auf 1/8 helligkeit abgefallen sind. Anschließend übernimmt man aus den neuen pixeldaten nur die höheren werte. Irgendwie sowas. Vielleicht hast du eine effizientere idee. Die Nachleuchtzeit soll pro scope einstellbar sein."**
Stand: umgesetzt. `persistence` an Scope und Oscilloscope (0 = aus, die Voreinstellung), gerechnet wie beschrieben (`Framebuffer.Afterglow`); mit Nachleuchten zeigt ein Spektrum auch, was zwischen zwei Bildern war. Die Geistersignale: Ein
Sweep mit `bidirectional` kehrte oben nicht um, sondern sprang mit Phase 0 auf die untere Frequenz; der Mittelwert wurde ohne das Fenster abgezogen (eine feste Linie ganz links); 0 dB war die stärkste Linie jedes einzelnen Bildes,
jetzt die der letzten Augenblicke. Ein Sweep ohne `bidirectional` springt weiterhin, das ist im Spektrum zu sehen (Fall 6973).

**Frage** (30.12.2026): Soll der Generator die Kopien für Zahlen auch innerhalb von Modulen anlegen?
**Antwort des Besitzers, 30.12.2026** (wörtlich): **"Zahlenkopien einbauen"** Stand: umgesetzt, dazu der C-Rumpf für `defined`-Zahlen und die bekannten Lambdas, die an derselben Stelle abgeschaltet waren. Es gilt für die eigenen Funktionen
eines Moduls; seine Schnittstelle bleibt gleich. Messung und Rest der Liste: [TYPED_CODEGEN](spec/TYPED_CODEGEN.md#was-module-noch-verlieren).

**Frage** (31.12.2026): Soll ich als Nächstes Zahlen auch über Modulgrenzen als C-Zahlen übergeben?
**Antwort des Besitzers, 31.12.2026** (wörtlich): **"Modulgrenzen angehen"** Stand: umgesetzt. Methoden mit `defined`-Zahlen haben für andere Module einen Eingang mit C-Typen, der im Hash der Schnittstelle steht; `l.Add(zahl)` und `l[i]`
einer Liste aus `core` stehen an der Aufrufstelle; private Felder einer Bibliothek haben ihren deklarierten Typ ([NATIVE_BACKEND](spec/NATIVE_BACKEND.md#parameter-und-rückgaben-als-c-typen)). Dabei fiel auf: ein Zeiger aus `unsafe`
prüft bei Array- und Objektfeldern nicht, was er schreibt, obwohl SPEC 8.3 es verlangt - in der VM und nativ (behoben, nächster Eintrag).

**Frage** (31.12.2026): Soll ich die fehlende Prüfung bei `unsafe`-Zeigern in VM und nativem Code nachrüsten?
**Antwort des Besitzers, 31.12.2026** (wörtlich): **"Zeigerprüfung bauen"** Stand: umgesetzt (SPEC 8.3, Fälle 6974 bis 6976). Die Lücke war größer als gemeldet: geprüft wurden nur Zahlen, `bool`, `char` und Texte, und bei einem Objekt aus
`any` nicht einmal die. Ein Zeiger auf ein Feld schreibt jetzt wie die Zuweisung `obj.x = v`, also auch mit Proben, Zugriffsrecht und Schutz eines Records. Mit behoben: `Reflect.Set` nahm für ein Feld `T xs[]` alles.

**Frage** (31.12.2026): Eine lokale Variable, deren Typ einen Typparameter nennt (`T v`, `List<T> l`), prüft der Zeiger noch nicht. Soll ich diese letzte Lücke auch noch schließen?
**Antwort des Besitzers, 31.12.2026** (wörtlich): **"Ja, schließ die Lücke bitte auch noch. Außerdem: Was ist mit der ersten zuweisung außerhalb des unsafe? v = "text" müsste doch auch schief gehen, wenn T ein int ist, oder?"** Stand:
umgesetzt, der Zeiger merkt sich beim `&`, was `T` dort ist (Fall 6977). Die normale Zuweisung war schon geprüft: `v = "text"` ist ein Übersetzungsfehler (TC001), ein Wert aus `any` wirft zur Laufzeit. Dabei gefunden und behoben:
`defined T` nahm im nativen Code `undefined` an, die VM warf (Fall 6978).

**Frage** (31.12.2026): Was von der Liste der offenen Punkte ist als Nächstes dran?
**Antwort des Besitzers, 31.12.2026** (wörtlich): **"Mir persönlich sind 7,9 und 10 momentan am wichtigsten. Haben wir noch genug freien speicher? Sonst räume vielleicht schonmal ein paar arbeitskopien weg"** und **"Ach und 6 sollten
wir unbedingt noch angehen"** (7: ein Objekt, das eine `changing`-Probe ablehnt, lebte bis zum Ende seines Besitzers; 9: die möglichen Speicherfehler aus ROADMAP_TASKS; 10: was Programme aus Modulen noch an Tempo verlieren;
6: `new Resource` im Code eines Plugins). Stand: 6, 7, 9 und 10 umgesetzt. Ein abgelehntes Objekt endet sofort (SPEC 8.14, Fall 6979). Zu 9: Vier Fehler waren echt und sind behoben: `ref o.f` nach dem Ende von `o` las fremden Speicher
(jetzt `DestroyedException`, Fall 6980); in der VM verlor `&x` seine Variable, wenn danach viele weitere deklariert wurden (6981); `ref` aus einem Thread auf etwas vom Hauptprogramm lief ohne Sperre (6982); und zwei Pakete, deren
Natives über Rückrufe einander aufrufen, blieben für immer stehen (`linkage/package-callbacks`). Die übrigen Notizen (`Pair(G.name, Change())`, Rückrufe von `Sort`) waren überholt: geprüft, kein Fehler mehr. 6 war seit dem
29.12.2026 gelöst (`linkage/plugin-resources`), nur die Notiz in ROADMAP_IDE war veraltet. Zu 10: Globale des Hauptprogramms und kleine Funktionen sind in Modulen jetzt so schnell wie in einem Stück oder fast so schnell; Aufrufe über ein
Interface (+50 %) und Texte (`words`, +31 %) bleiben langsamer. Tabelle und Rest: TYPED_CODEGEN "Was Module noch verlieren".

**Frage** (31.12.2026): Eine statische Variable als `ref`-Argument, z. B. `U.Take(G.s)`, wird ohne Fehler gebaut, wirft aber beim Ausführen eine Exception. Soll das funktionieren oder ein Buildfehler sein?
**Antwort des Besitzers, 31.12.2026** (wörtlich): **"ref unterstützen"** Stand: umgesetzt (SPEC 5.4.2, Bytecode-Befehl `AddressOfStatic`, Fall 6983). Ein `static readonly`-Feld ist dort ein Buildfehler (`E4052`, Fall 6984).

**Auftrag des Besitzers, 31.12.2026** (wörtlich): **"Schau dir die beiden gleich bitte auch nochmal an: * Noch langsamer: Aufrufe über ein Interface (+50 %) und Texte mit Dictionary (+31 %). * Nicht umgebaut: Überschreibbare Methoden bekommen Zahlen aus Bibliotheken weiterhin verpackt. Was das kostet, habe ich nicht gemessen. Außerdem noch eine frage: zahlen die nicht defined sind: können sie trotzdem schnell übergeben werden oder nicht? Im zweifel wäre die überlegung, ob man einen schnellen, auch platztechnisch halbwegs effizienten nullabletyp für die c-seite erzeugt."**
Stand: beide Punkte umgesetzt (Fälle 6985, 6986, `linkage/numbers-across-modules`). Aufrufe über ein Interface sind in Modulen so schnell wie in einem Stück, `words` ist noch 23 % langsamer. Ein eigener C-Typ für Zahlen, die `undefined` sein dürfen, ist gemessen und nicht gebaut: Er spart höchstens 0,15 ns je Aufruf (Windows 0,35 ns). Zahlen in TYPED_CODEGEN "Was Module noch verlieren" und "Zahlen, die `undefined` sein dürfen".

**Auftrag des Besitzers, 31.12.2026** (wörtlich): **"Ich habe noch etwas für nebenher: Der start des setup dauert etwas. es wäre schön wenn wir währenddessen ein "Vorbereiten.."- Fenster anzeigen könnte. vielleicht ein kleines mit progressbar im marquee stile"**
Stand: umgesetzt (`PreparingWindow.fxml`, `Prepared.fire` in der Vorlage Installer und im Setup von spark). Ein Thread stellt fest, was installiert ist und ob es läuft; dauert das länger als 250 ms, erscheint das kleine Fenster. Bei einem
Update fragt Windows dafür nach jedem Programm und jeder Bibliothek, das kann Sekunden dauern. Was vor dem ersten Befehl des Programms liegt (Prüfung durch den Virenscanner, Laden), kann ein Fenster des Setups nicht überdecken.
Die Suche nach einer Schrift mit ihrem Namen liest aus jeder installierten Schrift nur noch die Namen statt der ganzen Datei.

**Auftrag des Besitzers, 31.12.2026** (wörtlich): **"Mir fällt gerade auf, dass der assistent irgendwie nicht richtig startet. in der statuszeile steht erst, dass er gebaut würde und irgendwann "fire-assistant connected". aber es erscheint kein assistent"** und
**"Ach deshalb verschwindet spark teilweise nach dem start im hintergrund"**
Stand: umgesetzt, auf einem echten Windows noch nicht geprüft (wine blendet das Fenster nicht aus). spark startete den Assistenten mit `ProcessOptions.Hidden`; Windows wendet das auf das erste Fenster des Programms an, nicht nur auf die
Konsole. Er startet jetzt mit umgeleiteten Strömen ohne `Hidden` ("hiddenWithoutConsole" blendet kein Fenster mehr aus). Er nimmt spark beim Öffnen die Tastatur nicht mehr weg: `Window.ActivateOnShow = false` wirkt jetzt schon beim
Öffnen selbst (vorher aktivierte Windows das Fenster trotzdem). spark holt sein Hauptfenster nach vorn, bevor der Startbildschirm schließt. Ein Start, der länger als 2 s dauert, setzt den Assistenten nicht mehr in die Ecke oben links, und
ein Absturz ohne Text steht mit seinem Exitcode in der Ausgabe.

**Frage** (31.12.2026): 1. `ref` kann heute `readonly`-Felder von Objekten und `readonly`-Variablen verändern. Soll das ein Buildfehler werden? 2. `Resource.Find("name")` in einem Plugin sucht zuerst im Programm und dann in den Plugins. Soll das
eigene Plugin zuerst drankommen?
**Antwort des Besitzers, 31.12.2026** (wörtlich): **"Kümmere dich gerne erstmal um 1 & 2"** Stand: beides umgesetzt. 1: Variable `E4051`, Feld `E4052`, Feld eines Records `TC026` (SPEC 5.4.2, Fälle 6987, 6988); im eigenen Konstruktor bleibt es
erlaubt. Ist die Methode vor dem Aufruf nicht bekannt (Empfänger `any`), kommt nur der Wert an, und ein `ref`-Parameter wirft die `ArgumentException`. Dabei gefunden und behoben: ein `fire`-Block durfte eine globale `readonly`-Variable
überschreiben (Fall 6989). 2: im Code eines Plugins kommen dessen Dateien zuerst, dann das Programm, dann die anderen Plugins (`linkage/plugin-resources`, Bytecode-Stufe 25).

**Frage** (31.12.2026): Laut SPEC 8.6 setzt nur ein Konstruktor der Klasse selbst ihre `readonly`-Felder, der Compiler lässt es auch in abgeleiteten Klassen zu. Soll das ein Buildfehler werden?
**Antwort des Besitzers, 01.01.2027** (wörtlich): **"Dann lass uns die Spec anpassen. Ich finde es sinnig, sie auch von erben aus setzen zu können, so lang die beschränkung "nur im konstruktor setzbar" weiter gilt."** Stand: umgesetzt
(SPEC 8.6, Fälle 6990, 6991). Das Verhalten bleibt, die Fehlertexte nennen die abgeleiteten Klassen; `ref` im abgeleiteten Konstruktor gilt genauso.

**Besitzer, 01.01.2027** (wörtlich): **"Haben wir tatsächlich schon records in der sprache? immutables standen ja eigentlich noch als todo auf der liste. wenn wir da schon einen ansatz haben, ist das ja ein guter startpunkt"** Stand: Records gibt
es ([08-classes](language/08-classes.md#frozen-objects)): flach und tief unveränderlich, gleich nach Inhalt, `r with { ... }`. Es fehlen unveränderliche Arrays und Listen; ein Record nimmt deshalb keine auf (TC027). Noch nichts entschieden.

**Auftrag des Besitzers, 01.01.2027** (wörtlich): **"Entwurf schreiben"** Stand: Der Entwurf für unveränderliche Arrays steht in [FROZEN_ARRAYS](spec/FROZEN_ARRAYS.md); gebaut ist nichts, die vier Fragen in Abschnitt 9 sind offen.

**Antwort des Besitzers, 01.01.2027** (wörtlich): **"Deine Empfehlungen finde ich prinzipiell gut. Benutzen wir records schon an vielen stellen? Ich würde das wording tatsächlich gerne in frozen umstellen, da das deutlich klarer ist. Dann aber überall. Auch die objekte heißen dann frozen und nicht mehr record"**
Stand: Das Wort heißt überall `frozen`: `frozen Point { ... }` statt `record Point { ... }`, in Meldungen, Dokumentation, Datenmodell (`"frozen": true`; alte Dateien mit `"record"` werden gelesen) und im Code von forge und VM. `record Point {` ist E3220 und nennt das neue
Wort. Danach werden die Arrays nach den vier Empfehlungen gebaut, als `frozen int xs[]`.

**Besitzer, 01.01.2027** (wörtlich): **"Wichtig ist auch einwandfreie, typisierte übergabe als lambdaparameter oder typargument"**
Stand: umgesetzt, zusammen mit den eingefrorenen Arrays selbst ([FROZEN_ARRAYS](spec/FROZEN_ARRAYS.md), Fälle 6993 bis 7005, Bytecode-Stufe 26). `List<frozen int[]>`, `Dictionary<frozen int[], string>`, `T` = `frozen int[]` in eigenen generischen
Klassen und `int lambda<frozen int[]>` sind eigene Typen, beim Kompilieren und zur Laufzeit, in VM und nativ. Nicht gebaut: eingefrorene Puffer (`byte`, `word`), `frozen T xs[]` mit einem Typparameter, das Ablegen von Konstanten im Flash.

**Besitzer, 01.01.2027** (wörtlich): **"copy kopiert nur zwischen kompatiblen typen, oder? Mir geht es um das mapping zwischen objekten, bzw darum, ob wir dafür ein extra keyword einführen sollten."**
Stand: umgesetzt, siehe den nächsten Eintrag. Beim Fragen galt: `copy x` behält die Klasse, `copy!T x` wandelt nur Arrays, Listen, Dictionaries und deren Zahlen; `copy!PersonDto p` ist TC050, `copy!List<PersonDto> personen` wirft erst zur Laufzeit. Vorschlag: ein eigenes Wort
`map!PersonDto p`, auch mit `with { ... }` und für Listen: gleichnamige öffentliche Felder, ein Zielfeld ohne Quelle ist ein Buildfehler, überzählige Felder der Quelle entfallen.

**Auftrag des Besitzers, 01.01.2027** (wörtlich): **"Im Anschluss gehe bitte das Mapping an. Per Attribut [Map AnotherName] sollen Alternative namen fürs mapping definiert werden können. Diese werden in beide Richtungen benutzt. Wenn dadurch nicht mehr klar ist, von welchem feld das ziel seinen wert erhält, wird das zur compilezeit als fehler gemeldet."**
Stand: umgesetzt (SPEC 2.4.1, [Ownership](language/13-ownership.md), Fälle 7006 bis 7009, `linkage/map-in-library`, Bytecode-Stufe 27): `map!T x`, `map! x`, mit `with { ... }`; `[Map Name]` an Feldern und Properties, auf beiden Seiten und in beide
Richtungen; mehr als eine Quelle, keine Quelle oder ein unpassender Typ ist TC075, der eigene Name hat keinen Vorrang. Objekte darin, Listen, Dictionaries und Arrays werden mit abgebildet, Kreise (Kind kennt Elternteil) bleiben Kreise. Selbst festgelegt, weil nicht
gefragt: ein Zielfeld mit Anfangswert darf ohne Quelle bleiben; ein Konstruktor wird über seine Parameternamen versorgt; Objekte derselben Klasse verhalten sich wie bei `copy`. Dabei behoben: ein Attribut vor einer Auto-Property war ein Syntaxfehler;
`copy!List<FremdeKlasse>` ist jetzt ein Buildfehler (TC050) statt einer Ausnahme zur Laufzeit.

**Auftrag des Besitzers, 01.01.2027** (wörtlich): **"Das Problem mit der unsichtbaren Load-Methode sollten wir vielleicht noch beheben"**
Stand: umgesetzt (`linkage/imported-names`). Nach `#import "Base"` kannte die Typprüfung `Base.People.Load(p)`, aber nicht `People.Load(p)`: das Ergebnis wurde ohne Cast zu `any`. Statische Methoden, Felder und Properties importierter Klassen haben jetzt auch über den kurzen Namen ihren Typ.

**Auftrag des Besitzers, 01.01.2027** (wörtlich): **"Die vervollständigung und livefehler beim tippen waren teilweise sowieso noch überarbeitungswürdig. Das können wir gerne noch im anschluss angehen"**, dazu: **"Wichtig sind auch typen in paketen und anderen projekten der solution"**
Stand: umgesetzt ([FORGE_SERVE](spec/FORGE_SERVE.md), `ide/serve-completion-types`, `ide/serve-live-errors`). Die Vervollständigung leitet Typen mit ihren Typargumenten her, auch über Lambdas, Ketten und Bibliotheken, und stellt voran, was an der Stelle erwartet wird. Ein Syntaxfehler
oder ein unbekannter Name verdeckt die anderen Fehler nicht mehr; das gilt nur im Editor, der Build endet weiter beim ersten Syntaxfehler.

**Besitzer, 01.01.2027** (wörtlich): **"Zwei Punkte noch, bei denen ich mir nicht sicher bin, ob wir die können, aber sehr begrüßen würde: * Automatische Einrückung * Anzeigen von Typ bzw Methodeninfos per MouseOver. Bei mehreren Überladungen muss man irgendwie dazwischen wechseln können. Diese Zuordnung ist vielleicht bei den aktuellen Schritten relevant"**
Stand: umgesetzt ([Editor](ui/code.md), Fall 7010, `ide/serve-overloads`). Beides gab es in Grundzügen. Neu: Hover und Signaturhilfe zeigen `2/3` und wechseln mit Auf/Ab, Mausrad oder Klick auf einen Pfeil; eingerückt wird auch nach `(`, `[`, `=>` und `case`, bei schließenden
Klammern, in `///`-Kommentaren und beim Einfügen mehrerer Zeilen. Bei offenem Fenster mit mehreren Überladungen bewegen Auf/Ab nicht den Cursor, Escape schließt es.

**Auftrag des Besitzers, 01.01.2027** (wörtlich): **"Mir ist Punkt 9 relativ wichtig, da das für den entwickler unerwartet ist. also dass der thread währenddessen nicht frei wird."**
Stand: umgesetzt ([VM_C](spec/VM_C.md#threads), Fall 7011, `linkage/handlers-that-wait`). In der VM laufen die Aufrufe eines `await [...]` nebeneinander. Dabei gefunden und mit behoben: ein Handler, der wartet, hielt in der VM das Fenster an (die Anleitung sagte das Gegenteil);
ein Fenster, das auf sein nächstes Bild wartet oder ruht, ließ fire-Threads nicht rechnen; ein Rückruf, der schläft, während ein Thread dieselbe Bibliothek benutzt, stand mit ihm für immer still.

**Auftrag des Besitzers, 01.01.2027** (wörtlich): **"Ich habe noch ein zwei-drei Kleinigkeiten: * Setup: * Der Vorbereitungsdialog scheint sich nach dem Laden nicht zu schließen und es geht für die nächsten 1-2 minuten nicht weiter. Anschließend erscheint das fenster, aber der preparing-dialog schließt sich nicht. * Außerdem wäre schön, wenn beim klick auf den button, der die aktion startet, selbiger deaktiviert würde und der cursor zu einem kringel, bis die eventuelle elevation durch ist und zur fortschrittsseite gewechselt wurde * Assistent * Wird hinter dem Hauptfenster geöffnet und verschwindet auch dahinter. Er soll aber immer vor dem Fenster schweben, wenn er aktiv ist."**
Stand: umgesetzt (Vorlagen Installer und Uninstaller, Setup von fire, Pakete platform, process und windows). Ein Fenster, das `Close()` bekam, blieb auf dem Bildschirm, solange das Programm sein Objekt behielt: jetzt verschwindet es sofort, überall. Gewartet wurde auf die Frage,
welche Programme die Dateien benutzen: Windows wurde nach jeder EXE und DLL einzeln gefragt, und das Fenster fragte nach zwei Sekunden noch einmal selbst. Jetzt zeigt schon das Öffnen der Datei, ob sie gehalten wird, und gefragt wird in einem Thread (`TryProgramsInUse`). Nach dem
Klick sind die Knöpfe gesperrt und der Zeiger ist beschäftigt, bis die Rechte erteilt sind (`Installation.Starting`); Abbrechen geht weiter. Der Assistent wird gleich als oberstes Fenster angelegt und prüft das bei jedem Wechsel des vorderen Fensters nach. Unter Wine geprüft, wo er
schon vorher oben lag; auf echtem Windows steht der Test des Besitzers aus.

**Auftrag des Besitzers, 01.01.2027** (wörtlich): **"Super! Ich habe noch Punkte zum Assistenten. Es fällt auf, * dass er scheinbar keinen Zugriff auf geöffnete Dokumente in spark hat. Also solche die außerhalb des working-dir liegen. Er sollte bei der formulierung "geöffnetes dokument" mit irgendeinem tab in spark arbeiten können. * Auch ist das Verzeichnis standardmäßig auf einen alten wert gesetzt. Er sollte im Verzeichnis home/spark starten, wenn er mit spark verbunden ist, und bei laden einer solution oder eines projekts den ordner wechseln, sobald er inaktiv ist. * Darüber hinaus sollte er möglichst wissen, dass wir auch mit schaltungen arbeiten und da helfen können"**
Stand: umgesetzt ([assistant.md](ai/assistant.md)). Jede Frage geht mit Ordner, aktivem Tab und den Namen der übrigen Tabs an das Modell; es liest jeden offenen Tab ohne Nachfrage und ändert einen nach "Allow". Andere Dateien außerhalb des Ordners bleiben gesperrt. Beim Schließen der Solution bleibt
er in ihrem Ordner. Schaltungen bekommt er in Worten (`Schematic.Netlist`), Werte ändert er nach "Allow"; Bauteile setzen und verdrahten siehe den nächsten Eintrag. Mit beiden Modellen ausprobiert: das kleine Qwen3.5 0.8B nennt Schaltung und Werte, erklärt aber schlecht und ruft das Werkzeug zum Ändern selten auf; LFM3 1.7B
konnte beides.

**Auftrag des Besitzers, 01.01.2027** (wörtlich): **"Es wäre schön, wenn der assistent auch bauteile hinzufügen, löschen oder neu verdrahten könnte. Committe gleich aber gerne erstmal einen zwischenstand"**
Stand: umgesetzt. Das Modell nennt Bauteile, Pins und Knoten beim Namen (`Schematic.Change`, Werkzeug `change_circuit`, eine Änderung je Zeile); Platz und Leitungen findet fire selbst. Alle Änderungen eines Aufrufs gelten ganz oder gar nicht und sind ein Schritt im Undo.
Vor der Frage an den Benutzer probiert spark sie an einer Kopie; was nicht geht, bekommt das Modell mit dem Grund zurück.
Ausprobiert mit den lokalen Modellen an *timer555-blinker*: LFM3 1.7B entfernte ein Bauteil richtig und besserte einen abgelehnten Vorschlag nach, scheiterte aber an den meisten anderen Aufgaben; Qwen3.5 2B schaffte keine von vier. Das Werkzeug steht, zuverlässig bedienen können es die kleinen Modelle noch nicht.

**Besitzer, 01.01.2027** (wörtlich): **"In commit bed288dc braucht der start des setups immernoch relativ lang. einer der letzten stände vor dem popup war dagegen relativ schnell. So sieht das wartende setup im taskmanager aus:"** (Bild: 0 % CPU, "Angehalten")
Stand: umgesetzt (VM, Paket windows; [VM_C](spec/VM_C.md), `linkage/native-stands-in-system`). Seit dem kleinen Fenster sucht ein Thread nach der installierten Version. Das Setup läuft in der VM, und dort behielt das Hauptprogramm die gemeinsame Sperre, während ein Bild des Fensters auf
den Bildschirm wartete. Der Thread kam so je Bild nur für einen Systemaufruf an die Reihe und wartete den Rest der Zeit. Jetzt rechnen andere Threads weiter, solange das Bild wartet; das gilt für jedes VM-Programm mit Fenster. Nachgestellt unter Linux mit dem echten
Setup und 4000 Dateien: nach 1,7 Sekunden offen, vorher nach 85 Sekunden noch nicht. Auf echtem Windows steht der Test des Besitzers aus.

**Frage, 01.01.2027:** Gibt es noch offensichtliches Potential für Optimierungen? Sechs Punkte standen zur Wahl: (1) VM-Threads neben einem beschäftigten Hauptprogramm, (2) die Vorbereitung des Setups
(beim Start nur EXE und DLL prüfen), (3) Hilfsfunktionen der Laufzeit aufrufen statt einsetzen, (4) große Funktionen ohne Schleifen schwächer optimieren, (5) den zweiten Generatorlauf sparen,
(6) `frozen`-Objekte schneller anlegen.
**Antwort des Besitzers, 02.01.2027** (wörtlich): **"1, 3 und 5 wären gut"**
**Auftrag des Besitzers, 02.01.2027** (wörtlich): **"Gehe bitte noch Punkt 6 an"**
Stand: (1), (5) und (6) umgesetzt, (3) in Arbeit; (2) und (4) sind nicht beauftragt.
(1) [VM_C](spec/VM_C.md#threads): ein Thread, der aus einem Native ohne die gemeinsame Sperre zurückkommt, bittet den Inhaber um sie; der gibt sie nach 512 statt 4096 sicheren Punkten ab, und beide sehen
bei der Übergabe kurz nach, bevor sie im System warten. Ein Thread mit 20 000 kleinen Natives neben einem rechnenden Hauptprogramm braucht 0,2 statt 2,0 Sekunden, das Hauptprogramm verliert nichts.
Vom ersten Vorschlag (kurze Natives behalten die Sperre) bin ich abgewichen: ein Native kann auf etwas warten, das nur das Hauptprogramm tun kann.
(6) [TYPED_CODEGEN](spec/TYPED_CODEGEN.md#gebaut-und-gemessen), [VM_C](spec/VM_C.md#was-sich-die-vm-merkt), Fall 7015: `new` eines `frozen`-Objekts kostet nativ 28 % mehr als bei einer Klasse (vorher 80 %),
in der VM 14 % (vorher 45 %); `r with { ... }` ist nativ 3,5-mal und in der VM 1,8-mal so schnell. Die Regeln sind dieselben.
(5) [TYPED_CODEGEN](spec/TYPED_CODEGEN.md), `linkage/switches-first`: ein Programm aus Modulen erzeugt jedes Modul einmal statt zweimal (`shared`, und `static` mit Stripping 0-1). Der Generator braucht für
spark 78 statt 116 Sekunden; das erzeugte C und der Bauplan sind Byte für Byte gleich. Ein echter Bau von spark ist damit nicht gemessen.
