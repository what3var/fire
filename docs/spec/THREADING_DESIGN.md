# fire – Multithreading-Design

> **Stand 22.12.2026:** Die C#-Implementierung ist aus dem Repository entfernt (`src/`, `fire.sln`: die C#-VM mit M1, das C#-forge mit `fire.Native` und der
> C#-ember mit M3, zuletzt das C#-spark mit `fire.Testing` und `fire.Benchmarks`). forge ist C (`native/forge`), die VM ist C (`native/vm`), spark und ember sind
> fire (`tools/spark`, `tools/ember`). Namen der C#-VM in diesem Dokument (`VM.PollSignals`, `fire.Compiler.ReadingMethods`, ...) sind Geschichte;
> das Modell gilt in der VM in C und im nativen Backend.

Das Threading-Modell von fire (`fire`, `taking`/`sync`, Actors, `leave`/`terminate`, Globals und Sektionen) mit den Gründen für die
Entscheidungen. Es ist in der VM und im nativen Backend umgesetzt; die Sprachreferenz beschreibt die Benutzung
([Threads and actors](../language/15-threads-and-actors.md)), dieses Dokument die Semantik im Detail.

## 0. Grundphilosophie

Kein klassisches Java/C#-artiges Shared-Memory-Modell. Stattdessen:

- Kein generelles Shared Memory zwischen Threads.
- Keine Data Races auf normalen Objekten.
- Kommunikation über **Ownership-Kopien** (`taking`) und explizite
  **Synchronisationspunkte** (`sync`/`try sync`), nicht über implizite,
  überall mögliche gemeinsame Zugriffe.
- Actors als zusätzliches, bewusst *anderes* Kommunikationsmodell
  (Message-Passing), nicht als Sonderfall des Ownership-Modells.

Alle Entscheidungen unten sind Präzisierungen an den Rändern dieses
Kernmodells - das Kernmodell selbst steht.

## 1. Thread-Erzeugung: `fire`

```
fire { ... }
fire MethodA()
fire taking player { ... }
fire MethodA() taking player
fire with actorA { ... }
fire MethodA() with actorA taking player
fire handover conn { ... }
fire MethodA() taking player handover conn
```

- `taking X` (siehe Abschnitt 3): übergibt dem Kind-Thread eine isolierte
  Arbeitskopie von `X`.
- `handover X`: übergibt `X` **ohne Kopie** - für das, was nicht verdoppelt werden darf oder kann (eine `[NoCopy]`-Ressource wie ein
  `NativeHandle`). Wie bei `taking` geht alles mit, was von `X` aus über Felder und Elemente erreichbar ist (und was die Objekte besitzen): ein Teil,
  dessen Besitzer mitgeht, behält ihn, jeder andere (auch `X`) gehört danach dem Wurzel-Scope des neuen Threads, egal wem er vorher gehörte
  (wie bei `take`); die Teile verlassen den geteilten Bereich der Globals. Die Variable des Senders ist danach `undefined` (ein Zugriff auf ein
  Feld ist der übliche Fehler). **Jeder andere Verweis** auf die verschobenen Teile, der vor dem `fire` bestand (eine andere Variable, ein Feld, ein
  Element - beim Sender oder sonstwo, in jedem Thread, auch ein Global des Hauptprogramms, das der Thread liest), ist danach tot wie der auf ein
  zerstörtes Objekt: jede Benutzung ist die `DestroyedException` "Access to an object that was handed over to a thread ('fire handover')." (`an array`/
  `a buffer`; ist das Objekt im Thread schon zerstört: "Access to a destroyed object.") - statt eines Datenrennens. Benutzung heißt dasselbe wie bei
  einem zerstörten Objekt (Feld/Element lesen oder schreiben, `Length`, Methodenaufruf, `is of`/`!` einer Klasse, `throw`, `take`, `foreach`; `copy`/`flat` die `ArgumentException` wie bei einem zerstörten);
  `==`/`!=` (vergleicht das Objekt: der tote Verweis ist gleich dem des Threads), `== undefined` und `is of class` antworten. Umsetzung ohne
  zusätzliche Prüfung im heißen Pfad: die Teile bekommen beim `fire` eine **neue Identität** - in der VM eine neue Instanz an ihrer Stelle (gleiche
  Felder, Besitzer, Besitz; die Verweise unter den Teilen und die Werte des Threads zeigen auf sie, die alte ist tot, `HandedOverTo` zeigt auf die neue;
  `Runtime.ObjectHandover.MoveAll`), nativ die nächste Generation ihres Handle-Slots (`handOverAll`; `g_slots.born` unterscheidet "übergeben" von
  "zerstört" für den Text). Die Prüfungen, die ein zerstörtes Objekt schon finden, finden so auch diese Verweise. Mit `#performance` wird nichts geprüft.
  Kosten (Callgrind, ein Programm, das 3 Mio. Objekte anlegt, vergleicht, liest und zerstört): ohne Threads +0,4 % Instruktionen (ein Speichern pro
  freigegebenem Slot), mit Threads +1,7 % (der Text der `DestroyedException` braucht den ganzen Wert); die VM hat keine neue Prüfung. Ein Original mit
  `taking`-Kopien gilt für deren `sync` danach als weg (`undefined`). Was der Thread später selbst teilt (in `sync global { }` einem Global zuweist), ist
  ein neuer Verweis und funktioniert wie jedes Objekt, das ein Thread teilt. Am Ende des Threads werden sie zerstört, ihre Destruktoren laufen im Thread. Wiederholbar und mit `taking`
  mischbar wie `taking` (`fire handover a handover b taking c`), auch in der Aufrufform. Abgelehnt wird vor jedem Kopieren und Verschieben (eine
  `ArgumentException` am `fire`, der Thread startet nicht): ein Lambda oder Pointer in einem Feld/Element ("'handover' rejected: lambda values
  cannot be handed to a thread."), und in einem Fire-Thread ein Teil der Globals des Hauptprogramms; eine Variable des Hauptprogramms im Thread
  ist schon beim Übersetzen ein Fehler. Actors und zerstörte Objekte bleiben geteilte Verweise. Nicht bei `fire global`.
- **Argumente von `fire M(args)`** (SPEC 2.1, "erster Slot"): ein Argument, das **direkt ein frisches `new`** ist (`fire M(new Job(3))`), geht ohne
  Kopie an den Thread - ein **Handover** wie `fire M(j) handover j`: das Objekt und alles, was es besitzt, gehört danach dem Methodenscope im neuen Thread
  (die Prüfungen von `handover` gelten: Lambdas und Pointer in Feldern lehnen das `fire` ab). Jedes andere Argument - eine Variable, ein Feld, ein
  Aufrufergebnis, ein Array-Literal, `copy x` - wird wie bei `taking` kopiert (alles Erreichbare); die Kopie gehört dem Methodenscope im Thread, das
  Original bleibt, wo es ist (ein unbeanspruchtes Original - ein Aufrufergebnis, ein Literal - stirbt am Ende der Anweisung des Senders).
- `with actorA` (siehe Abschnitt 2): bindet eine Actor-Referenz (Handle,
  keine Kopie) in den Fire-Block ein.
- Beide Bindungen sind unabhängig voneinander kombinierbar.
- Fire-Threads haben **keine Rückgabewerte**. Wer wissen muss, wann ein
  Thread fertig ist, nutzt eine Actor-Nachricht (z.B.
  `actorA.respond("finished")`) als expliziten, objektorientierten
  "Join"-Ersatz - es gibt keinen impliziten Join-Mechanismus.
- Ein Fire-Thread endet automatisch am Blockende, oder vorzeitig durch
  `leave` (Abschnitt 6).

## 2. Actors

**Implementierungsstand: vollständig umgesetzt** (Laufzeit + Sprachsyntax,
siehe Abschnitt 8) - `actor Name { ... }`, `fire ... with actorA { ... }`,
`process actorA`/`try process actorA`.

Actors sind eine **eigene Deklarationsart**, keine normalen Klassen (z.B.
`actor Foo { ... }` statt `class Foo`) - das ist eine bewusste Abweichung
von der ursprünglichen Formulierung "Actor ist ein normales Runtime-Objekt",
weil diese mit dem Ownership-Modell nicht konsistent wäre: entweder würde
ein Actor wie jedes andere Objekt per `taking` kopiert (dann würden
Antworten ins Leere laufen, da niemand außerhalb des Kind-Threads die
Kopie sieht), oder er würde als Referenz durchgereicht (dann wäre er ein
Shared-Memory-Loch, genau das, was das Modell vermeiden soll).

Stattdessen:

- Jeder Actor ist an seinen **Heimat-Thread** gebunden (der Thread, der
  ihn erzeugt hat).
- Ein Methodenaufruf auf einer Actor-Referenz von **irgendeinem** Thread
  aus (inklusive des Heimat-Threads selbst) erzeugt **keine direkte
  Ausführung**, sondern eine **Nachricht in der Mailbox** des Actors.
- Der Heimat-Thread arbeitet seine Mailbox selbst ab, über zwei neue
  Schlüsselwörter (bewusst symmetrisch zu `sync`/`try sync`):
  - **`process actorA`** - blockierend: wartet, bis eine Nachricht
    ankommt, und führt sie aus.
  - **`try process actorA`** - nicht-blockierend: `true`, wenn eine
    Nachricht verarbeitet wurde, sonst `false`.
- Damit kann der Heimat-Thread wahlweise eine reine Nachrichtenschleife
  sein (`while (true) { process actorA }`) oder eigene Arbeit mit
  gelegentlichem Nachsehen mischen
  (`while (running) { try process actorA; doOtherWork() }`) - die Sprache
  erzwingt keine feste Event-Loop-Struktur.
- **Argumente einer Nachricht** (SPEC 2.1, 2.4): ein **unbeanspruchtes** Argument (`copy x`, ein Aufrufergebnis, ein Array-Literal) gehört der
  **Nachricht**, solange sie in der Mailbox liegt; sie gibt es an den Methodenscope weiter, wenn der Heimat-Thread sie ausführt (dort gelten die Regeln
  eines Aufrufs: die Methode behält es mit `TakeTo`/`take`, sonst stirbt es am Ende des Aufrufs). Ein Argument, das **direkt ein frisches `new`** ist
  (`a.Add(new Item(1))`), geht als **Handover** in den Heimat-Thread (es und alles von ihm Erreichbare; Verweise von vorher sind tot, wie bei
  `fire handover`). Ein Argument, das nicht unbeansprucht ist (eine Variable, ein Feld), wird wie bisher als Verweis übergeben und bleibt bei seinem
  Besitzer. Eine Nachricht, die nie ausgeführt wird (das Programm endet), zerstört, was sie besitzt.
- Actor-**Referenzen** (Handles) dürfen frei zwischen Threads herumgereicht
  werden - sie sind leichtgewichtig (keine Kopie des tatsächlichen
  Actor-Zustands), das ist der einzige bewusste, kontrollierte Bruch mit
  "kein Shared Memory".

## 3. Ownership-Kopien: `taking`

```
fire taking player { player.health -= 10 }
```

- `taking X` erzeugt eine **vollständige, isolierte Tiefenkopie** von **allem, was von X aus erreichbar ist** (Felder, Array-Elemente:
  Objekte, Arrays, Puffer) - egal, wem die Teile im Original gehören (ein Objekt, auf das X nur verweist, ein Array-Literal in einem Feld
  samt seiner Objekte). Jeder Teil wird einmal kopiert (geteilte Teile und Zyklen bleiben es in der Kopie). Eine Kopie, deren Original einem
  ebenfalls kopierten Objekt gehörte, gehört dessen Kopie; alle anderen Kopien (auch die Wurzel) gehören dem Wurzel-Scope des neuen Threads.
  Main-Thread-Objekt und Kind-Thread-Kopie sind danach vollständig getrennt, kein Shared Memory. Kopiert wird beim `fire` im startenden
  Thread (VM und nativ gleich), bevor der neue Thread läuft.
- **Nicht kopierbar** sind Lambdas und rohe Pointer (`unsafe`/`&`) in einem Feld oder Element, und eine Instanz einer `[NoCopy]`-Klasse:
  das `fire` wirft vorher eine `ArgumentException` ("'taking' rejected: lambda values cannot be copied for a thread." bzw. der
  `[NoCopy]`-Text), nichts wird kopiert, der Thread startet nicht.
- Jede `taking`-Kopie trägt eine **versteckte Rückverknüpfung** zu ihrem
  Original - notwendig, damit `sync`/`sync flat` (Abschnitt 4) überhaupt
  wissen, wohin zurückgeschrieben werden soll.
- Das Original wird nicht vorzeitig destruiert, solange noch eine lebende,
  potenziell zurücksynchende `taking`-Kopie existiert (Checkout-artige
  Lebenszeitverlängerung) - siehe auch Abschnitt 5 (Locking).

## 4. Synchronisation: `sync` / `try sync` / `sync flat` / `try sync flat`

### 4.1 Varianten

|                    | blockierend | nicht-blockierend |
|--------------------|-------------|--------------------|
| Voller Baum        | `sync X`    | `try sync X`       |
| Nur direkte Kinder | `sync flat X` | `try sync flat X` |

Rückgabewerte (einheitlich für alle vier Varianten):

- **`true`** - erfolgreich synchronisiert.
- **`false`** - nur bei den `try`-Varianten: Lock war belegt, nichts
  passiert, Aufrufer kann später erneut versuchen.
- **`undefined`** - das Sync-Ziel (das Original, siehe Abschnitt 3)
  existiert nicht mehr. Eindeutig unterscheidbar von "Lock belegt". Ein
  guter natürlicher Zeitpunkt für ein `leave` im aufrufenden Thread.

`sync X`/`sync flat X` (ohne `try`) **blockieren**, bis der Lock verfügbar
ist - sie geben deshalb nie `false` zurück, nur `true` oder `undefined`.

### 4.2 Semantik

- Rekursiver `sync`: steigt durch den **gesamten** Objektgraphen (SPEC-
  Beispiel: `player` → `inventory` → `items`/`gold`, `stats`, ... - alle
  Ebenen werden synchronisiert).
- `sync flat`: nur die **direkten Kinder** des angegebenen Knotens. Bei
  Objekten sind das die Felder; bei Arrays sind die **Elemente** die
  direkten Kinder (nicht das Array selbst als Kind seines Besitzer-
  Objekts - `sync flat player` synct also nicht `player.inventory.items`,
  aber `sync flat player.inventory.items` synct `items[0]`, `items[1]`,
  ...).
- Quelle überschreibt Ziel, **Last-Writer-Wins** - keine
  Konfliktauflösung, keine Versionsnummern, kein Merge, kein
  Change-Tracking.

### 4.3 Objektreferenzen bei `sync flat` (Fall A/B/C)

| Fall | Quelle | Ziel | Ergebnis |
|------|--------|------|----------|
| A | != null | == null | Komplette Kopie des Objekts wird erzeugt |
| B | == null | != null | Ziel wird `null`; verliert es dadurch Ownership, läuft die Destruct-Kaskade |
| C | != null | != null | Referenz bleibt bestehen, **kein** rekursiver Sync |

Wichtig zum Verständnis von Fall A: es entsteht eine **neue, unabhängige
Instanz** im Zielbaum - keine Referenzverknüpfung mit der Quelle. Nach
diesem Zeitpunkt divergieren beide wieder unabhängig, bis ein erneuter
Sync stattfindet.

### 4.4 Arrays

Arrays werden bei `sync flat` als **möglichst exakte 1:1-Kopie** der
Quelle behandelt: das Ziel-Array wird zuerst auf die Länge der Quelle
gebracht (wachsen oder schrumpfen), danach werden die Fall-A/B/C-Regeln
elementweise angewendet.

### 4.5 Locking

- **Ein Lock für jeden Zugriff** - nicht nur für `sync`-Operationen,
  sondern auch für ganz normale Lese-/Schreibzugriffe vom **besitzenden**
  Thread selbst. Nur so ist "keine Data Races" wirklich garantiert (sonst
  wären Torn Reads möglich, wenn der Haupt-Thread mitten in einem
  laufenden Sync liest).
- Kosten-Optimierung: der Lock-Mechanismus muss nur für Objekte aktiv
  sein, die **jemals** Ziel von `taking` waren (ein Flag, einmalig beim
  ersten `taking`/`fire` gesetzt) - reine Single-Thread-Objekte, die nie
  mit einem Fire-Thread in Berührung kommen, zahlen keinen Overhead.
- **Lock-Reihenfolge**: Locks werden in einer festen, globalen Reihenfolge
  erworben (z.B. nach Objekt-Erzeugungsreihenfolge/ID, nicht nach
  Aufrufreihenfolge im Code), um klassische AB-BA-Deadlocks bei
  verschachtelten/überlappenden Syncs zu vermeiden. **Offener
  Implementierungspunkt**: `taking` auf ein Unterobjekt, dessen Vorfahre
  bereits an einen anderen Thread ausgecheckt ist, braucht besondere
  Behandlung (denselben Lock wie der Vorfahre verwenden, oder verbieten) -
  hier ist besondere Sorgfalt bei der Umsetzung nötig.

## 5. Exceptions über Thread-Grenzen

- **`resume()` darf ausschließlich vom werfenden Thread selbst aufgerufen
  werden.** Die Continuation (Frames/Scope/IP) ist Ausführungszustand
  *einer bestimmten* VM-Instanz - sie darf niemals von einer anderen
  VM-Instanz/einem anderen Thread aus mutiert werden (das wäre keine
  gewöhnliche Data Race mehr, sondern potenzielle Interpreter-Korruption).
- Ein Exception-**Objekt** darf trotzdem eine Thread-Grenze überqueren
  (als normale Daten, über `sync`, eine Actor-Nachricht, oder die
  Zustellung einer unbehandelten Exception an `catch threads(...)`, siehe
  Abschnitt 6) - aber **beim Grenzübertritt wird die Resumability
  automatisch verworfen**. Ein späterer `resume()`-Versuch auf der
  herübergereichten Kopie wirft einen klaren Fehler ("nicht mehr
  fortsetzbar, Thread-Grenze überquert"), kein stiller No-Op.
- Möchte ein außenstehender Thread trotzdem Einfluss auf eine offene
  Continuation nehmen, geschieht das ausschließlich indirekt: der
  werfende Thread selbst fragt (über `sync`/Actor-Nachricht) beim
  außenstehenden Thread nach der gewünschten Information und ruft
  `resume()` dann selbst auf. Die Entscheidungshoheit über `resume()`
  bleibt immer beim werfenden Thread.

## 6. Thread-Beendigung: `leave`, unbehandelte Exceptions, `terminate`

Drei klar getrennte Mechanismen:

### 6.1 `leave` - einen einzelnen Fire-Thread verlassen

```
fire {
    if (cancelled) leave
    DoWork()
}
```

- Intern eine spezielle Exception (`ThreadLeaveException` oder ähnlich),
  die **nicht** von normalen `catch`/`catch(e)`-Blöcken *innerhalb* des
  Threads gefangen werden kann - sonst würde ein harmloser, generischer
  `catch (e) { ... }` irgendwo im Code versehentlich das `leave` abfangen
  und den Thread am Beenden hindern.
- Läuft beim Verlassen durch alle offenen `finally`-Blöcke (korrektes
  Aufräumen/Destruktoren), endet dann still am Rand des jeweiligen
  Fire-Blocks. Danach wird der **globale Scope** freigegeben (`destruct()`
  für alles, was ihm gehört - offene Streams werden so geschlossen; in einem
  Fire-Thread nur für Objekte, die er selbst angelegt hat, nicht für seine
  Kopien von Objekten des Hauptprogramms). Im **Hauptprogramm** wartet `leave`
  dafür - wie das normale Programmende - erst auf alle laufenden Fire-Threads.
  Das Verlassen wirkt **sofort**, unabhängig vom Ausführungsmodus: der aufrufende
  Thread geht direkt in einen `Halt`, auch mitten in einer Property, einem
  Destruktor oder einer Operator-Überladung (dort wird das geordnete Abwickeln
  nachgeholt, sobald die Verschachtelung zurück ist).
- **Prüfpunkte:** Signale (`terminate`, eine zugestellte Fire-Thread-Exception,
  `leave` per API) werden nicht vor jeder Instruktion geprüft, sondern an den
  sicheren Punkten - Schleifen-Rücksprung, Aufruf, nach einem nativen Aufruf und
  beim `leave`/`terminate` selbst - mit einem einzigen Vergleich eines globalen
  Signalzählers (siehe VM.PollSignals). Das Beenden ist keine C#-Exception,
  sondern Zustandsumschaltung (Sprung auf einen `Halt`-Chunk), damit es sich nach
  C++ ohne Exceptions übertragen lässt. Eine Exception aus
  einem anderen Thread in einen laufenden Thread zu werfen ist ohnehin nicht möglich.
- **Muss nirgendwo zugestellt werden** - kein `catch threads(...)` nötig,
  kein Fehler. Ein `leave` ist ein gewollter, sauberer Ausstieg; das
  Programm läuft normal weiter, der Thread ist einfach zu seinem
  natürlichen Ende gekommen.

### 6.2 Unbehandelte Nutzer-Exception in einem Fire-Thread

```
catch threads(ExceptionType e)
{
    // ...
}
catch threads()
{
    // Fallback für alles andere
}
```

- Syntax analog zum bestehenden catch-ohne-try-Muster.
- Eine Exception, die innerhalb eines Fire-Threads nicht gefangen wird
  (und **nicht** `leave` ist), wird als **Kopie ohne Resumability**
  (Abschnitt 5) zum **Main-Thread** transportiert und läuft dort in einen
  aktiven `catch threads(...)`-Handler, falls vorhanden. Die Zustellung
  erfolgt kooperativ, am nächsten sicheren Punkt im Main-Thread (analog zu
  `terminate`, Abschnitt 6.3).
- **Eigentum (Stand 17.12.2026):** die Exception gehört unterwegs niemandem
  (wie ein Rückgabewert). Der Thread (oder der Auftrag von `fire global`/
  `fire on`) wird erst vollständig abgebaut - seine Scopes, sein globaler
  Scope, die Destruktoren auch der `handover`-Objekte -, dann geht sie an den
  Main-Thread; was ihr gehört reist mit, ihre Strings als Kopien für den
  Main-Thread (wie bei `await on`). Der Handler besitzt sie wie ein
  `catch`-Block in seinem eigenen Scope: sie stirbt mit ihm, mit Destruktor;
  `kept = take e` nimmt sie heraus, `kept = e` zeigt danach auf ein totes
  Objekt (`DestroyedException`). Referenzen der Exception auf Objekte des
  Threads, die nicht ihr gehören, sind im Handler tot (die Objekte gingen mit
  dem Thread). Früher blieb sie im globalen Scope ihres Threads (ein
  "Friedhof") bis zum Programmende.
- Der Handler läuft auf dem Main-Thread (nicht auf einem separaten
  Koordinations-Thread) - dadurch entsteht kein Konflikt mit der
  `resume()`-Regel aus Abschnitt 5: das Exception-Objekt ist an dieser
  Stelle bereits eine Kopie ohne Resumability, ein `resume()`-Versuch im
  Handler bekommt denselben "nicht mehr fortsetzbar"-Fehler wie überall
  sonst nach einem Grenzübertritt - kein Sonderfall nötig.
- **Kein passender `catch threads(...)` registriert**: das ganze Programm
  bricht ab, wie bei einer unbehandelten Exception im Main-Thread heute
  schon: Meldung, Abbau der offenen Scopes und der Globals mit ihren
  Destruktoren, die Exception stirbt zuletzt, Exitcode 1. Danach (Stand
  17.12.2026 (3)) ruft das Programm keinen Handler mehr: was die anderen
  Threads - die jetzt wie bei `terminate(1)` gehen, ihre `finally`-Blöcke
  laufen - noch schicken, wird gemeldet und mit Destruktor zerstört; dasselbe
  gilt, wenn ein Handler selbst wirft. Eine Ausnahme, die beim Programmende
  von keinem Handler genommen wurde (`terminate`, `leave`), wird ebenfalls
  gemeldet und zerstört, Exitcode 1.
- **`terminate` und `catch threads`:** läuft das Programm wegen `terminate`
  aus, geht die Ausnahme eines Threads, der beim Verlassen wirft (ein
  `finally`, das `throw` ruft), trotzdem an den Handler; der Handler (und der
  Abbau der Ausnahme) läuft mit abgeschalteten Signalen (`g_leaving`), das
  `terminate` unterbricht ihn nicht. Früher unterbrach es ihn beim ersten
  Aufruf, die Ausnahme blieb in der Warteschlange und das Ende des
  Hauptprogramms wartete ewig (`fire_mainDone` wartet auf eine leere
  Warteschlange).

### 6.3 `terminate` - globaler Not-Aus

```
terminate()
terminate(42)
terminate(new ExitInfo("Wartungsmodus", 3))
```

```
catch terminate(v)
{
    // letztes Aufräumen/Logging, läuft (schließlich) im Main-Thread
}
```

- Stoppt **alle** Threads (inklusive Main-Thread) - das globale Pendant
  zu `leave`.
- **Endgültig, nicht umkehrbar.** Der `catch terminate(v)`-Handler ist ein
  reiner Beobachtungs-Hook (letztes Log/Cleanup) - er kann das Beenden
  **nicht** verhindern, anders als ein normaler `catch`. Nach dem Handler
  (oder wenn keiner registriert ist) endet der Prozess in jedem Fall.
- **Synchronisiert beenden**: Jeder Thread bemerkt das globale
  Terminate-Signal kooperativ an seinem nächsten sicheren Punkt (z.B. bei
  jedem Funktionsaufruf/jeder Schleifen-Iteration), löst dort intern ein
  `leave`-artiges Signal aus und läuft durch seine eigenen `finally`-
  Blöcke. Der tatsächliche Prozess-Exit wartet, bis **alle** Threads ihr
  Aufräumen abgeschlossen haben, bevor das Programm tatsächlich endet -
  "erst räumen alle auf, auch wenn das Dach brennt". Kein Thread wird
  mitten in einem `finally` abgeschnitten, nur weil ein anderer (z.B. der
  Main-Thread) schneller fertig war.
- Aufrufbar von **jedem** Thread (Main oder Fire) - ein Not-Aus muss von
  überall auslösbar sein. Der aufrufende Thread geht dabei - wie bei `leave` -
  **sofort** in einen `Halt`, auch wenn ein anderer Thread `terminate` schon
  ausgelöst hat (kein weiterer Befehl nach dem Aufruf).
- **Sanftes Ende für alles:** Nach dem Abwickeln aller Threads (`finally`,
  Destruktoren der Scopes) läuft das Ende wie beim normalen Programmende: das
  Hauptprogramm wartet auf den letzten Fire-Thread und zerstört **danach** den
  globalen Scope (`destruct()` der Globals, offene Streams werden geschlossen);
  jeder Fire-Thread zerstört zuvor seine eigenen Objekte. Der
  `catch terminate(v)`-Handler läuft auf dem Main-Thread direkt nach dessen
  eigenem Abwickeln, also VOR dem Zerstören der Globals.
- **Erster Aufruf gewinnt**: wird `terminate` gleichzeitig von mehreren
  Threads mit unterschiedlichen Werten aufgerufen, gewinnt der erste, der
  das globale Signal setzt - alle weiteren `terminate`-Aufrufe werden zu
  No-Ops (das Programm wird ja ohnehin schon beendet).
- **Rückgabewert/Exit-Code**: `terminate` kann einen beliebigen Wert
  mitnehmen (Klasse, `int`, o.ä.). Dieser Wert ist zweifach sichtbar:
  1. Im `catch terminate(v)`-Handler als `v`.
  2. Nach vollständigem Prozessende über eine neue Eigenschaft
     `VM.ExitValue`, auslesbar vom einbettenden Code (Host), der die VM
     gestartet hat - praktisch ein Exit-Code. `undefined`, falls das
     Programm regulär durchgelaufen ist (kein `terminate` aufgetreten).

## 7. Globale Variablen

**Implementierungsstand: umgesetzt** (Runtime.GlobalsBroker, siehe BYTECODE.md Abschnitt 33).

Die globalen Variablen gehören dem **Hauptprogramm** (seiner VM). Fire-Threads arbeiten nach dem **DoEvents-Prinzip** mit ihnen - es gibt
keinen Snapshot und keine Kopie mehr:

- **Lesen direkt.** Ein Fire-Thread liest Globals live (auch Felder von Objekten, Array-Elemente, statische Felder), geschützt durch einen
  gemeinsamen Lock. Beim ersten `fire` wird alles, was die Globals erreicht (Objekte samt Besitz, Felder, Arrays, statische Felder), in den
  **geteilten Bereich** aufgenommen (Locking aktiv); was dem globalen Scope später gehört, kommt automatisch dazu. Ohne `fire` kostet das nichts.
  Nicht geschützt sind Objekte, die von den Globals nur über einen Verweis erreichbar werden, nachdem das erste `fire` schon lief (sie sind dann
  weder besessen noch beim Start erreichbar gewesen).
- **Schreiben nur in einer Sektion.** Jede Änderung am geteilten Bereich - Zuweisung an ein Global, Feldzuweisung an ein globales Objekt,
  Array-Element, statisches Feld - ist aus einem Fire-Thread nur innerhalb einer **Sektion** möglich. Jede einzelne dieser Änderungen meldet sich
  selbst an (der Thread wartet), oder man fasst mehrere in `sync global { ... }` zusammen. Die Sektion wird erst erteilt, wenn das
  Hauptprogramm **`sync globals`** ausführt: es arbeitet die Anmeldungen der Reihe nach (FIFO) ab, immer nur EINE zugleich, während es selbst
  wartet. Es gibt also genau einen Schreiber zur Zeit, und der Zustand ist für das Hauptprogramm jederzeit klar. Einfache Werte werden
  genauso überschrieben wie Objekte.
- **Methodenaufrufe** eines Fire-Threads auf ein Objekt des geteilten Bereichs laufen als Ganzes in einer Sektion (auch deren Lesen-Ändern-
  Schreiben ist damit atomar). Statische Methoden und Methoden von Objekten, die dem Thread selbst gehören, nicht.
  **Ausnahme Warten:** schläft oder wartet der Thread innerhalb einer solchen Methode (`Sleep`, die Wartefunktionen der Geräte wie `WaitFor`/
  `WaitForString`, die Netz-Wartefunktionen, die über `Sleep` pollen), gibt er seine Sektion für die Dauer des Wartens frei und nimmt sie danach
  wieder (sonst würde ein Thread, der in einer Methode pollt - z.B. `TryAccept` -, das Hauptprogramm aushungern, das Sektionen nur beim Warten
  vergibt). Atomar ist die Methode also nur bis zum nächsten Warten.
  **Ausnahme Lesen:** eine Instanzmethode, deren eigener Rumpf nur liest (keine Zuweisung außer an eigene Locals, kein `take`/`&`, kein `delete`,
  keine Thread-Anweisungen - `FunctionProto.ReadsOnly`, der Compiler bestimmt es, `fire.Compiler.ReadingMethods`), läuft im Thread wie die
  Lesezugriffe, die sie macht (`list[i]`, `table.Get(i)`): was sie unterwegs ändert, ist wieder ein Auftrag oder eine Sektion für sich.
- **Das Hauptprogramm in einem Native:** ruft es eine native Funktion eines Pakets auf und gibt ihr kein Objekt, Array oder keinen Puffer des
  geteilten Bereichs, ist es für die Dauer des Aufrufs „unterwegs“ (nativ `fire_awayBegin`/`fire_awayEnd` um den Aufruf, VM
  `NativeAwayBegin`/`GlobalsBroker.AwayBegin`): ein Thread, der lesen will, nimmt seinen Platz an der Sperre der Globals, eine Sektion nimmt sich der
  Thread selbst (eine zur Zeit), und ein Methodenaufruf auf ein Objekt der Globals läuft dann im Thread in einer Sektion (wie in `sync global`)
  statt als Auftrag. Zurück wartet das Hauptprogramm auf eine laufende Sektion wie nach einem Warten. Ein Callback des Natives in fire-Code
  (`callLam`, `call_lambda` der Bibliotheken) holt es vorher zurück. Das Losgehen kostet ein Speichern; nur wenn ein Thread seinen Platz nahm, wartet
  es bei der Rückkehr.
- **Ein Thread in einem Native:** ruft ein Fire-Thread eine native Funktion eines Pakets auf, hält er die Sperre der Globals dafür nur, wenn ein
  Argument zum geteilten Bereich gehört oder hineinführen kann (ein Objekt, ein Array von etwas anderem als Zahlen, ein Zeiger, ein Puffer oder Array,
  das dem globalen Scope gehört; nativ `fire_natArg`). Sonst - Zahlen, Strings und Lambdas (auch die aus dem geteilten Bereich gelesenen: sie
  gehören dem Thread, siehe unten), eigene Puffer und Zahlen-Arrays - läuft das Native ohne die Leseseite: der Thread nimmt sie nicht, und hält er
  sie, gibt er sie vor dem Aufruf ab (nativ `fire_natBegin`). Ein langes Native (Komprimieren, Hashen, Rechnen) hält so
  weder das Hauptprogramm noch die Threads auf, die das Paket nicht benutzen; nur wer dasselbe Paket ohne `"threadSafe"` aufruft, wartet auf dessen
  Sperre. Wartet das Hauptprogramm (oder eine Sektion) auf die Leser, geben sie die Leseseite am nächsten sicheren Punkt ab (Rücksprung einer
  Schleife, Eintritt einer Funktion), nicht erst nach 4096 sicheren Punkten. Reihenfolge der Sperren: erst die der Globals, dann die eines Pakets; wer die eines Pakets ohne die der Globals hält, gibt sie
  zurück, bevor er auf die der Globals wartet (ein Callback des Natives in fire-Code). In einem Debug-Build (mit der GIL) wartet das Hauptprogramm für
  die Dauer eines Natives, kommt danach aber sofort dran. Die VM serialisiert die Aufrufe je Paketbibliothek (ein Mutex je Bibliothek).
- **Was ein Thread aus dem geteilten Bereich liest, nimmt er** (nativ; wie `taking`, nur ohne Kopie): eine Zahl ist ohnehin eine Kopie; ein String
  oder ein Lambda aus einer globalen Variablen, einem statischen Feld, einem Feld eines geteilten Objekts oder einem Element eines geteilten Arrays
  bekommt beim Lesen - unter der Leseseite - einen eigenen Zähler des Threads (`FIRE_DOM_LOAD`, `FIRE_DOM_TAKE` in `fire_rt.h`), den sein
  Temporär-Pool bis zum Ende des Scopes hält. Der Text eines Strings ändert sich nie, geteilt ist nur der Zähler, und der ist für alles, was im
  geteilten Bereich steht, atomar (`R_SHARED`, gesetzt von dem, der es dort ablegt). Gibt der Thread danach die Leseseite ab (sicherer Punkt, Native)
  und ersetzt das Hauptprogramm oder eine Sektion den Wert, bleibt der gelesene gültig - vorher war er nur geliehen und konnte unter dem Thread
  freigegeben werden (`U.Pair(G.name, U.Slow())`). Ein Objekt oder Array bleibt ein Handle, das jeder Zugriff unter der Leseseite neu prüft. Das
  Hauptprogramm zahlt dafür einen Test auf die Art des Werts und auf „bin ich ein Thread“, nur bei Strings und Lambdas, nur in Programmen mit Threads.
  Mit der GIL gilt dasselbe (der Zähler ist dann der einfache). Nicht abgedeckt: das Hauptprogramm selbst leiht weiter (auch ohne Threads:
  `U.Pair(G.name, U.Change())`, wenn `Change` `G.name` ersetzt), Zeiger auf Felder. Puffer sind kein Fall dafür: siehe 7.1.
- **`sync globals`** ist ein Ausdruck (liefert die Anzahl der bearbeiteten Einträge - auch der `fire global`-Aufträge, die es selbst ausführt) und gilt
  im Hauptprogramm; in einem Fire-Thread liefert es 0. Ein Auftrag läuft immer für sich: an den sicheren Punkten eines laufenden Auftrags wird die
  Warteschlange nicht abgearbeitet (sonst liefe der nächste Auftrag vor dem Ende des vorigen).
  Wer es nie aufruft, lässt die Threads an ihrer ersten Änderung warten - das ist der Vertrag. Am **Programmende** (auch nach `leave`/`terminate`)
  bedient das Hauptprogramm die Warteschlange, solange Threads leben, und zerstört erst danach seine Globals; endet es, bevor ein Thread
  fertig ist (z.B. durch eine unbehandelte Exception), werden wartende und künftige Sektionen sofort gewährt.
- **`sync global { ... }`** (Fire-Thread): der Block läuft als eine Sektion, mit den echten Globals UND den Locals des Threads; Lesen-Ändern-
  Schreiben ist atomar. Er wird intern zu `try { ... } finally { Sektion beenden }` - `break`/`continue` daraus heraus sind erlaubt (das `finally`
  gibt die Sektion dabei frei). Im Hauptprogramm ist der Block einfach ein Block.
- **`fire global { ... } [taking X ...]`**: wie `sync global`, aber ohne Warten: der Thread reiht einen **Auftrag** ein (ein Lambda mit den
  `taking`-Werten als Parametern, Objekte als Kopie) und läuft sofort weiter. Das Hauptprogramm führt ihn beim nächsten `sync globals` mit den
  echten Globals aus; eine unbehandelte Exception darin geht wie die eines Fire-Threads an `catch threads`. Der Block sieht die Locals des
  Threads nicht (nur die `taking`-Erfassungen) und kein `this`. Im Hauptprogramm ist es ein Auftrag an sich selbst für das nächste `sync globals`.
- **Grenzen:** Ein Zeiger (`&`) auf ein Global ist im Thread nicht möglich. `x++` auf ein Array-Element der Globals braucht einen
  `sync global`-Block. Mit der Direktive `#noshadow` sieht der Thread keine Globals.
- **Automatisches Abarbeiten: `#globaljobs safepoints|sleep|sync`.** Das Hauptprogramm arbeitet die Warteschlange (Sektionen der Fire-Threads,
  `fire global`-Aufträge, Host-Callbacks) **selbst** ab, ohne dass es `sync globals` schreibt - wo genau, legt die Build-Einstellung fest; VM und
  nativer Build verhalten sich in jedem Modus **gleich** (dieselben Stellen, also auch derselbe Rückgabewert von `sync globals`):

  | Modus | sichere Punkte für die Warteschlange |
  |---|---|
  | `safepoints` (Standard) | der **Rücksprung einer Schleife** (nach jedem Durchlauf von `while`/`do`/`for`/`foreach`), **`Sleep`** (auch `Sleep(0)`), die **Wartefunktionen** (`WaitFor`, `WaitForString`, `WaitUntil`, während sie warten), `sync globals`, Programmende |
  | `sleep` | nur `Sleep` und die Wartefunktionen, `sync globals`, Programmende |
  | `sync` | nur `sync globals` und das Programmende (`#nosync` ist der alte Name dafür) |

  Die anderen Wartestellen des Hauptprogramms zählen als Wartefunktionen: das Empfangen aus einem Kanal, `await`, eine `Completion`, die Antwort
  eines Aktors, das Warten auf einen Socket (Lesen, Annehmen von `Net`/`Http`; `blockUntilServing` in fire_rt.h); `Process.WaitForExit` und
  `IO.FileWatcher.WaitForChanges` warten mit Schleifen und `Sleep`. Host-Callbacks sind die Lambdas, die eine Bibliothek von einem eigenen Thread
  ruft (die Handler von `IO.FileWatcher`), und die Dienste der Bibliotheken (`hostRequest`: die Zyklen eines gestarteten `WindowManager`).
  **Kein** sicherer Punkt für die Warteschlange: ein Aufruf (Funktion, Methode, Konstruktor, Lambda), ein `return`, eine native Funktion (`print`,
  `Window.Tick`, ein Lesen vom Gerät, ein Native eines Pakets wie `IO.Directory.Exists`), eine einzelne Anweisung. Die Liste ist bewusst klein und billig: der Rücksprung prüft einen Zähler (VM) bzw. ein
  Bit (nativ), nur wenn etwas eingereiht wurde, wird abgearbeitet. `leave`/`terminate` anderer Threads und die Ausnahmen der Fire-Threads
  (`catch threads`) wirken weiter auch beim Aufruf und nach einer nativen Funktion. **Nicht** automatisch abgearbeitet wird in einem Destruktor
  (er läuft mitten in einer Anweisung), in einem laufenden Auftrag oder Host-Callback (jeder läuft für sich, der nächste beginnt nie in ihm) und im
  Handler von `catch threads`/`catch terminate`; in einer Property, einem Operator, einem Lambda, das eine Bibliotheksfunktion ruft (`Where`, `Sort`),
  und in der Nachricht eines Aktors schon (ihre Schleifen und `Sleep` sind sichere Punkte wie sonst). Der Modus gilt für die Warteschlange des
  Hauptprogramms, egal wer einreiht (das Hauptprogramm selbst, ein Fire-Thread, ein Host-Thread). Ein Thread, dessen Sektion nicht drankommt, wartet -
  in `sleep` also bis zum nächsten `Sleep` des Hauptprogramms, in `sync` bis zum nächsten `sync globals`.
  **Wo eingestellt:** `#globaljobs <modus>` im Quelltext (Top-Level, gilt fürs ganze Programm; mehrere: die letzte), `"globalJobs"` in den
  Einstellungen eines Projekts ([Projects and solutions](../tools/projects.md)), `"globalJobs"` in fire.native.json (Standard eines nativen Builds), `--global-jobs <modus>` auf der
  Kommandozeile. **Rangfolge** wie bei `#floatwidth`: Kommandozeile > Projekt > Direktive im Quelltext > fire.native.json > `safepoints`.
  Zu beachten: `safepoints` kann bei jedem Schleifendurchlauf eingreifen, ein Wert, den das Hauptprogramm gerade gelesen hat, kann sich danach also
  ändern - wer das nicht will, nimmt `sleep` oder `sync`. Umsetzung: VM `VM.AutoSyncAt`/`PollQueueAtLoop`/`PollWhileWaiting` (Zähler `s_queued`,
  `_noAutoSyncDepth`), nativ `pollLoop`/`mainPoll(waiting)`/`g_globalJobs`/`g_noSyncDepth` in fire_rt.h; der Compiler setzt `SetAutoSync <modus>`
  an den Programmanfang (0 = sync, 1 = safepoints, 2 = sleep; nur wenn nicht `safepoints`).
- **Host-Callbacks.** Ein Callback von einem fremden Thread (z.B. ein Seriell-Ereignis) läuft nicht mehr auf einer isolierten Kopie, sondern wird dem
  Hauptprogramm eingereiht (`VM.PostCallback`) und dort mit den echten Globals ausgeführt - automatisch (wie `#globaljobs` sagt) oder bei `sync globals`. Eine
  unbehandelte Exception darin geht als Text an den Host. Läuft das Hauptprogramm nicht (mehr), gilt weiter die isolierte Kopie (VM, `FireRuntime.CallCallback`: Objekte kopiert, Arrays
  geteilt); sie folgt den `[NoCopy]`-Regeln wie jede Kopie: erreicht ein Global (ein Feld, ein Element) eine `[NoCopy]`-Instanz, wird vor jedem Kopieren
  abgelehnt - der Callback läuft nicht, der Host bekommt die `ArgumentException` als Text einer unbehandelten Exception ("'Res' cannot be copied
  ([NoCopy]) - 'host callback' would copy an instance of it, which exists only once."); ebenso ein Lambda/Pointer in einem Feld. Nativ gibt es diesen Weg
  nicht: ein Host-Dienst (`hostRequest`) läuft nur im Hauptprogramm, nach seinem Ende keiner mehr - kopiert wird also nie. Callbacks, die beim
  Programmende noch eingereiht sind, verfallen.

### 7.0 Objekte und Arrays des Bereichs: Lebensdauer

**Implementierungsstand: umgesetzt** (nativ `SlotEntry.dom`, `leafAlive`, `FIRE_DOM_STALE`, `FIRE_SELF_LOST` in fire_rt.h; ROADMAP_TASKS 1f).

Ein Objekt oder Array des geteilten Bereichs (auch die Arrays von Listen und Dictionaries der Globals, Arrays von Zahlen wie von Werten) liest ein
Fire-Thread unter der Leseseite der Sperre der Globals. **Garantiert:** sein Speicher wird nie freigegeben, solange ein Thread zwischen der Prüfung
und dem Zugriff ist; zerstört das Hauptprogramm (oder eine Sektion) es, wirft der nächste Zugriff jedes Threads die `DestroyedException`, ein
Zugriff, der schon lief, endet auf dem alten Wert. Ein String oder Lambda, den der Thread vorher daraus gelesen hat, gehört ihm (eigener Zähler).

- **Die Markierung im Slot.** Die Slot-Tabelle wird nie freigegeben; jeder Eintrag trägt neben der Generation die Markierung des Bereichs (gesetzt
  mit dem Flag 64, gelöscht, wenn der Slot einen neuen Wert bekommt oder der Wert in einen Thread wandert). `leafAlive` nimmt für einen markierten
  Slot **zuerst** die Leseseite und vergleicht **dann** die Generation - vorher war es umgekehrt, und dazwischen gab das Hauptprogramm frei.
- **Warum das reicht:** Was zum Bereich gehört, gibt nur frei, wer die Schreibseite hält - das Hauptprogramm, solange es läuft, eine Sektion allein.
  Ein Thread, der die Leseseite hält, sieht also lebendig, was lebendig bleibt, bis zu seinem nächsten sicheren Punkt (dort gibt er sie ab). Keine
  Gräber wie bei den Puffern: deren Elemente liest ein Thread ohne Sperre.
- **Was über einen sicheren Punkt hinaus als lebendig galt, wird neu geprüft:** die C-Helfer eines typisierten Arrays in einer Schleife nach dem
  Rücksprung, wenn sich der Bereich geändert haben kann (`FIRE_DOM_STALE`: ein Thread, der die Leseseite abgegeben hat; das Hauptprogramm nach einer
  Sektion oder einem Auftrag, `g_domChanges`); `self` einer Methode nach dem sicheren Punkt ihres Eintritts (`FIRE_SELF_LOST`); `self` nach einem
  Rücksprung (Flow.SelfAlive).
- **Kosten:** ein Programm ohne Threads ist Befehl für Befehl dasselbe. Mit Threads lädt `leafAlive` ein Byte mehr aus demselben Eintrag.
- **Offen:** Schleifen der Runtime, die fire-Code rufen, während sie ein Array halten (ein Callback von `Sort`, ein Native, das zurückruft); Zeiger
  auf Felder (`ref o.f`) eines Objekts des Bereichs; mit `#performance` wird nichts geprüft.

### 7.1 Globale Puffer: geteilter Speicher

**Implementierungsstand: umgesetzt** (nativ `bufRetire`, `FIRE_BUF_LD`/`FIRE_BUF_ST` in fire_rt.h; Sprachdoku: 15-threads-and-actors.md „Global
buffers: shared memory“).

Ein **Puffer** (`byte[]`, `word[]`) des geteilten Bereichs - in einer globalen Variablen oder einem statischen Feld, in einem Feld eines Objekts der
Globals, als Element eines ihrer Arrays oder Listen - ist **geteilter Speicher** wie ein Speicherblock mehrerer Threads in C. Für seine **Elemente**
gilt die Regel der Sektionen nicht:

- **Elemente ohne Sperre und ohne Sektion.** Jeder Thread liest und schreibt sie direkt: keine Leseseite der Sperre der Globals, keine Sektion, kein
  Auftrag, keine Ausnahme, weil der Thread ihn nicht besitzt (nativ liest `bufOf` das Flag nicht; `sharedValue` ist für Puffer immer falsch, die
  Schreibpfade `aset`/`arraySet` nehmen für Puffer keine Sektion). In der VM ebenso (das Element wird direkt geschrieben).
- **Garantiert: Speichersicherheit.** Grenzen werden geprüft wie immer; der Speicher eines Puffers wird nie freigegeben oder wiederverwendet, solange
  ein Thread noch mitten in einem Zugriff darauf sein kann. Nativ ohne GIL: zerstört das Hauptprogramm (oder eine Sektion) einen solchen Puffer,
  während Fire-Threads laufen, ist er sofort tot (neue Generation des Handles: der nächste Zugriff überall ist die `DestroyedException`), sein
  Speicher aber ein **Grab** der Epochen der verliehenen Records (`g_lentGraves`, `lentReclaim`): freigegeben, wenn jeder Fire-Strang (alle sind
  Leser, `lentJoin` in `threadRecBegin`) seitdem einen sicheren Punkt passiert hat oder wartet. Ein Zugriff ist Prüfung der Generation und Zugriff
  ohne sicheren Punkt dazwischen; ein Strang meldet seine Epoche alle 4096 sicheren Punkte und bei jedem Warten (drei atomare Operationen). Ein
  Elementzugriff kostet nichts zusätzlich. Betroffen sind nur Puffer, die das Hauptprogramm zerstört, und solche mit dem Flag des geteilten
  Bereichs (oder solange verliehene Records leben); die eigenen Puffer eines Threads gehen sofort. Mit der GIL liest niemand, während der Zerstörer
  läuft: sofort frei. In der VM verwaltet der Speicher sich selbst.
- **Was die Adresse länger als einen Zugriff hält:** ein Native eines Pakets, das einen Puffer des Bereichs bekommt, läuft mit der Leseseite
  (`fire_natArg`: das Flag `F_SHARED`, das Puffer des Bereichs jetzt tragen) - das Hauptprogramm hält die Schreibseite, solange es läuft, zerstört
  also nicht währenddessen; ein Callback oder Warten im Native meldet keine Epoche (`g_natDom`), der Speicher wartet also auf das Native. Natives, die
  warten, kopieren die Bytes vorher (Konvention, z.B. `Device.WaitFor`). `inline c`/`extern`, die Schleifen der Runtime über einen Puffer (Kopien,
  Umwandlungen) haben keinen sicheren Punkt: die Epoche deckt sie. Ein `ref b[i]` wird bei jeder Benutzung geprüft wie ein Element.
- **Garantiert: Zerstören sieht jeder.** Nach `delete`, einer Zuweisung, die den alten Puffer zerstört, oder dem Ende des Besitzers wirft der nächste
  Zugriff jedes Threads die `DestroyedException`; ein Zugriff, der schon lief, endet normal (auf den alten Bytes).
- **Nicht garantiert:** Reihenfolge und Atomarität zwischen Threads. Ein Wettlauf liefert den alten oder neuen Wert, bei einem `word` ggf. eine
  Mischung (die Runtime verspricht keinen Schreibvorgang in einem Schritt; auf den 64-Bit-Desktopzielen ist es praktisch ein ausgerichteter Store,
  auf 16 Bit nicht); ein `byte` ist alt oder neu. **Sichtbarkeit** ist erst nach einer synchronisierenden Operation sicher: Sektion (`sync global`,
  eine Änderung eines Globals durch den Thread) und das Lesen danach, `sync globals`, Senden und Empfangen über einen Kanal, Nachricht an einen
  Aktor und ihre Bearbeitung/Antwort, Erfüllen einer `Completion` und das `Wait()`, das es sieht, Start eines Threads (für das vorher Geschriebene)
  und sein Ende (`await`).
- **ThreadSanitizer:** die Elementzugriffe sind unter TSan ohne GIL relaxed atomics (`FIRE_BUF_LD`/`FIRE_BUF_ST`; sonst einfaches C, dieselben
  Lade-/Speicherbefehle): der beabsichtigte Wettlauf wird nicht gemeldet, die Thread-Fälle bleiben ohne Data Race. Natives und Kopien der
  Runtime über einen Puffer, den ein anderer Thread gleichzeitig schreibt, meldet TSan weiterhin (beabsichtigt, aber nicht markiert).
- Puffer, die ein Thread selbst besitzt, mit `taking` (Kopie) oder `handover` bekam: unverändert seine. Ein Puffer des Bereichs kann ein Thread nicht
  per `handover` weitergeben (er besitzt ihn nicht).

## 8. Offene Implementierungspunkte (bewusst hier vermerkt, nicht vergessen)

- **Sprachsyntax-Stand**: `fire { ... }`/`fire taking X { ... }` (auch
  mehrfach: `fire taking X taking Y { ... }`)/`fire with actorA { ... }`
  (auch kombiniert, in beliebiger Reihenfolge)/`fire MethodA(args)
  [taking/with-Klauseln]` (Aufrufform, siehe Parser.ParseFireCallForm),
  `sync X`/`try sync X`/`sync flat X`/`try sync flat X`, `leave`,
  `terminate(wert)`, die globalen Deklarationen `catch threads(...)`/
  `catch threads()`/`catch terminate(v)`, sowie `actor Name { ... }`
  (auch `actor extends X { ... }`/`class extends AktorName { ... }`) und
  `process X`/`try process X` sind ALLE als echte Sprachsyntax umgesetzt -
  KEINE offenen Randfälle mehr aus der ursprünglichen Liste. `catch
  threads(...)`/`catch terminate(v)` sind dabei bewusst NUR an
  Top-Level-Programmposition erkannt (siehe Parser.ParseProgram) -
  innerhalb eines Blocks verschachtelt kollidieren sie sonst mit dem
  bestehenden "catch ohne try erweitert den Block"-Feature.
- **`fire MethodA(args)` ist reines Parser-Sugar** (siehe Ast.FireStmt-Doku/
  Parser.ParseFireCallForm) - erzeugt KEINEN eigenen AST-Knoten, sondern
  entzuckert direkt zu einem normalen `FireStmt`: `this` und jedes Argument
  werden wie zusätzliche `taking`-Erfassungen unter internen Namen
  (`__fire_this__`, `__fire_argN__`) gebunden, der Body besteht aus einem
  einzigen synthetischen Methodenaufruf darauf. Dadurch kein einziger
  zusätzlicher Resolver-/Compiler-/VM-Codepfad nötig.
- **BUGFIX**: `taking` eines PRIMITIVEN Werts (int/string/bool/...) belegte
  vorher keinen Slot (die Kopierlogik prüfte nur `Kind == ValueKind.Class`
  und tat für alles andere schlicht nichts) - wurde beim Entwurf von `fire
  MethodA(args)` entdeckt (Methodenargumente sind oft primitiv) und
  behoben (siehe Runtime.FireRuntime.FireVmTaking).
- **Actor-Methodenaufrufe sind IMMER asynchron**, auch vom eigenen
  Heimat-Thread aus (auch `this.andereMethode()` INNERHALB einer
  Actor-Methode) - eine bewusste Vereinfachung: es gibt (noch) keine
  Unterscheidung "synchron, weil selber Thread" vs. "asynchron, weil
  fremder Thread". Ein Actor kann sich also nicht direkt selbst
  aufrufen, ohne über die eigene Mailbox zu gehen (`process`/
  `try process` auf sich selbst).
- **`base.Methode()`/Konstruktor-Verkettung sind NICHT über die Mailbox
  umgeleitet** - nur der allgemeine, virtuelle `obj.Methode()`-Aufruf
  (`OpCode.CallMethod`) prüft auf eine Mailbox; `CallBaseMethod`/
  Konstruktions-Pfade laufen synchron durch, wie bei normalen Klassen -
  sonst könnte z.B. eine Actor-Konstruktor-Kette nie fertig laufen.
- **Fire-Block sieht die echten Hauptprogramm-Globals** (siehe
  Abschnitt 7 und Resolving.Resolver.ResolveFireStmt/Runtime.FireRuntime.FireVmTaking).
  Beim Betreten eines `fire`-Blocks wird JEDE Hauptprogramm-Variable unter
  ihrem eigenen Namen sichtbar, an DENSELBEN Slots wie im Hauptprogramm - lesend
  direkt (kein Snapshot mehr), schreibend über Sektionen (Abschnitt 7).
  Eine `taking`/`with`-Erfassung MIT DEMSELBEN NAMEN schattiert das
  gleichnamige Global ganz normal (die Erfassung ist dann gemeint). Die
  Slots der Erfassungen liegen hinter denen der Globals im privaten Scope des Threads. Per **`#noshadow`**-Direktive
  (Ast.NoShadowDirective, wirkt fürs GANZE Programm, unabhängig davon, VOR
  oder NACH welchem `fire`-Block sie als Top-Level-Anweisung steht - MUSS
  dafür aber eine Top-Level-Anweisung sein, nicht verschachtelt in einer
  Klasse/Methode) komplett abschaltbar - dann verhält sich jeder
  `fire`-Block wieder wie vor Einführung der Globals-Sicht (nur `taking`/
  `with`, keine andere Hauptprogramm-Variable sichtbar).
- **`return` innerhalb eines `fire`-Blocks** wird abgelehnt (wie außerhalb
  jeder Funktion) - konsistent mit "keine Rückgabewerte" (Abschnitt 1).

- **Lock-Reihenfolge bei verschachtelten/überlappenden `taking`/`sync`**
  (Abschnitt 4.5) - braucht besondere Sorgfalt, sonst sind AB-BA-Deadlocks
  möglich, jetzt, wo `sync` (ohne `try`) tatsächlich blockiert.
- **VM-Architektur**: Die aktuelle VM ist eine einzelne Instanz mit
  global-veränderlichem Zustand (`_frames`, `_currentScope`, `_ip`, ...).
  Für echtes Multithreading braucht **jeder Thread seine eigene
  VM-Instanz**. Kompilierte, unveränderliche Strukturen (`RuntimeClass`,
  `FunctionProto`, `Chunk`) können sicher zwischen VM-Instanzen geteilt
  werden; alles Laufzeit-Veränderliche nicht. Das ist eine deutlich
  größere Umbaustelle als die bisherigen Sprachfeatures - ein neues
  Subsystem (Thread-Lifecycle, echte OS-Locks, Cross-Thread-
  Kopieralgorithmus für `taking`, Mailbox-Implementierung für Actors),
  keine reine Spracherweiterung.
- **Kooperative Prüfpunkte**: sowohl `terminate` als auch die Zustellung
  unbehandelter Exceptions an `catch threads(...)` brauchen dieselbe
  Art "sicherer Punkt" (Funktionsaufruf-/Schleifengrenze) - sollte als
  ein gemeinsamer Mechanismus implementiert werden, nicht zweimal separat.
