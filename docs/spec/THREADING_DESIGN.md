# Threads: das Modell im Detail

Das Threading-Modell von fire (`fire`, `taking`/`sync`, Actors, `leave`/`terminate`, Globals und Sektionen) mit den Gründen für die
Entscheidungen. VM und native Programme benutzen dieselbe Umsetzung (`native/runtime/fire_rt.h`): die VM immer mit der GIL, ein nativer Build je nach
Ziel ohne ([NATIVE_BACKEND](NATIVE_BACKEND.md)). Die Sprachreferenz beschreibt die Benutzung ([Threads and actors](../language/15-threads-and-actors.md)), dieses
Dokument die Semantik.

## 0. Grundphilosophie

Kein klassisches Shared-Memory-Modell wie in Java oder C#. Stattdessen:

- Kein generelles Shared Memory zwischen Threads.
- Keine Data Races auf normalen Objekten.
- Kommunikation über **Ownership-Kopien** (`taking`) und explizite
  **Synchronisationspunkte** (`sync`/`try sync`), nicht über implizite,
  überall mögliche gemeinsame Zugriffe.
- Actors als zusätzliches, bewusst *anderes* Kommunikationsmodell
  (Message-Passing), nicht als Sonderfall des Ownership-Modells.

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
  zusätzliche Prüfung im heißen Pfad: die Teile bekommen beim `fire` eine **neue Identität**, die nächste Generation ihres Handle-Slots
  (`handOverAll`; `g_slots.born` unterscheidet "übergeben" von "zerstört" für den Text). Die Prüfungen, die ein zerstörtes Objekt schon finden, finden so auch diese Verweise. Mit `#performance` wird nichts geprüft.
  Kosten (Callgrind, ein Programm, das 3 Mio. Objekte anlegt, vergleicht, liest und zerstört): ohne Threads +0,4 % Instruktionen (ein Speichern pro
  freigegebenem Slot), mit Threads +1,7 % (der Text der `DestroyedException` braucht den ganzen Wert). Ein Original mit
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

Actors sind eine **eigene Deklarationsart** (`actor Foo { ... }`), keine normalen Klassen. Als normales Objekt passten sie nicht zum Ownership-Modell: entweder würde
ein Actor per `taking` kopiert (dann liefen Antworten ins Leere, weil niemand außerhalb des Kind-Threads die Kopie sieht), oder er ginge als Referenz durch (dann wäre er
ein Shared-Memory-Loch).

Stattdessen:

- Jeder Actor ist an seinen **Heimat-Thread** gebunden (der Thread, der
  ihn erzeugt hat).
- Ein Methodenaufruf auf einer Actor-Referenz von **irgendeinem** Thread
  aus (inklusive des Heimat-Threads selbst) erzeugt **keine direkte
  Ausführung**, sondern eine **Nachricht in der Mailbox** des Actors.
- Der Heimat-Thread arbeitet seine Mailbox selbst ab, über zwei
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
  `fire handover`). Ein Argument, das nicht unbeansprucht ist (eine Variable, ein Feld), wird als Verweis übergeben und bleibt bei seinem
  Besitzer. Eine Nachricht, die nie ausgeführt wird (das Programm endet), zerstört, was sie besitzt.
- **Aufrufe sind immer Nachrichten**, auch vom eigenen Heimat-Thread aus (`this.Andere()` in einer Methode des Actors). Direkt laufen nur `base.Methode()` und die
  Kette der Konstruktoren - sonst würde ein Actor nie fertig.
- **`ref`-Parameter**: ein Aufruf ohne `await` ist ein Fehler (`TC061`), denn die Variable gibt es vielleicht nicht mehr, wenn der Actor schreibt; verdächtige Stellen
  sind die Warnung `TC062` ([SPEC](SPEC.md) 5.4.2).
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
  potenziell zurücksynchende `taking`-Kopie existiert - siehe auch Abschnitt 5 (Locking).

## 4. Synchronisation: `sync` / `try sync` / `sync flat` / `try sync flat`

### 4.1 Varianten

|                    | stellt sich an | stellt sich nicht an |
|--------------------|-------------|--------------------|
| Voller Baum        | `sync X`    | `try sync X`       |
| Nur direkte Kinder | `sync flat X` | `try sync flat X` |

Rückgabewerte (einheitlich für alle vier Varianten):

- **`true`** - erfolgreich synchronisiert.
- **`false`** - nur die `try`-Varianten: ein anderer Thread schreibt gerade beim Besitzer des Originals oder wartet
  schon darauf; nichts ist passiert (4.5).
- **`undefined`** - das Sync-Ziel (das Original, siehe Abschnitt 3)
  existiert nicht mehr. Ein
  guter natürlicher Zeitpunkt für ein `leave` im aufrufenden Thread.

`sync` wartet, bis das Original geschrieben werden darf (4.5), auch hinter anderen Threads. `try sync` stellt sich nicht an: ist niemand vor ihm, wartet es
wie `sync` auf den nächsten sicheren Punkt des Besitzers und schreibt. Ein Besitzer, der rechnet, ist kein Grund für `false`. Ein Original, das es nicht mehr
gibt, ist immer `undefined`, auch wenn gerade ein anderer Thread schreibt.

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

Kein Objekt hat eine eigene Sperre, und ein gewöhnlicher Zugriff auf eigene Objekte kostet nichts. Gesperrt wird der **Besitzer** des Originals, nicht das Original:

- `sync` läuft als **Sektion** des Threads, dem das Original gehört. Gehört es dem Hauptprogramm, ist es eine Sektion wie bei den Globals (Abschnitt 7): das Hauptprogramm hält an einem
  sicheren Punkt an. Gehört es einem anderen Fire-Thread, wird dieser gefragt (`threadRecAsk`), hält an seinem sicheren Punkt an und wartet, bis geschrieben ist (`threadRecDone`), einer nach dem
  anderen. So liest der Besitzer keine halb geschriebenen Daten und braucht für seine eigenen Zugriffe keine Sperre.
- **Mit GIL** (die VM; native Builds mit GIL) gilt dasselbe. Das GIL allein genügt nicht: ein Thread gibt es auch mitten in einem `sync global { }` ab und in einem Destruktor, den ein `sync` ausführt.
  `sync` wartet also auch dort, bis die Sektion des anderen zu Ende ist.
- **Lesen wartet auch** (DECISIONS, Nachtrag 25.12.2026 (6)): liest ein Fire-Thread den geteilten Bereich - ein Global, ein statisches Feld, ein Objekt oder Array der Globals -, während ein anderer in
  einem `sync global { }` ist, wartet er, bis es zu Ende ist. Er sieht nie einen halben Stand, egal ob der Code des Threads selbst, eine Methode oder ein Lambda liest. Die eigene Sektion liest sofort.
  Ohne GIL leistet das die Leseseite der Sperre (Abschnitt 7). Mit GIL gibt es sie nicht; dort sagt `g_sectRun`, dass eine Sektion läuft. Die VM fragt es vor jedem Befehl zusammen mit "ein Debugger
  hängt dran" (`g_vmLook`, ein Laden für beides, also ohne zusätzliche Kosten), und nur wenn eine läuft, sieht `vmSectReads` nach, ob der Befehl liest. Native Builds fragen vor dem Lesen eines
  Globals oder statischen Felds (`xLoadShared` im Generator, `FIRE_DOM_WAITS`) und in `leafAlive`. Der Wartende bedient Anfragen an seine Originale; `terminate`, Token und Zeitlimit beenden das
  Warten wie bei `sync` (`sectReadWait`) - in der VM und nativ, mit und ohne GIL. Weil dabei andere in seine Originale schreiben können, hält der generierte Code vorher fest, was er aus ihnen nur
  geliehen hat, und prüft danach seine Annahmen über Arrays und `this` neu; das kostet nur, wenn wirklich gewartet wird.
  Eine Ausnahme bleibt nativ: hat der Thread die Referenz schon und liest nur noch das Objekt oder Array der Globals (`leafAliveDom`, `leafAliveSect`), wartet er mitten in einer Operation. Er
  bedient dann niemanden, und ohne GIL gibt er auch seinen Worker nicht her. `terminate`, Token und Zeitlimit beenden auch dieses Warten.
- **Kein Warten auf sich selbst**: in einem eigenen `sync global { }` schreibt `sync` sofort in ein Original des Hauptprogramms; ebenso ein `sync` in einem Destruktor, den das eigene `sync` ausführt.
- **`terminate` und Abbruch** (`until`: Token, Zeitlimit) beenden das Warten. Die Anfrage wird zurückgenommen (`sectionGiveUp`), nichts ist geschrieben. Ein Thread, der schon beim Verlassen ist (`finally`,
  Destruktoren), wartet dagegen bis zum Ende.
- **Keine Verklemmung durch Reihenfolge**: wer auf einen anderen Thread wartet, gibt eine gehaltene Sektion des Hauptprogramms vorher zurück (`sectionYieldBegin`/`sectionYieldEnd`) und bedient beim
  Warten selbst Anfragen anderer (`blockUntil`). Ein `sync` hält nie zwei Sektionen. Eine Reihenfolge haben nur die Sperren darunter: die der Globals vor der eines Packages (`DomLock` in fire_rt.h).
- **Möglich bleibt eine Verklemmung zweier Destruktoren**: während ein `sync` in einen Fire-Thread schreibt, hält es dessen Sektion auch dann, wenn ein Destruktor läuft, den es auslöst. Schreibt dieser
  Destruktor selbst mit `sync` in den Besitzer, den gerade ein anderer Thread beschreibt, und dessen Destruktor umgekehrt in den ersten, warten beide aufeinander. Die Laufzeit erkennt das nicht; nur
  `terminate` oder ein Zeitlimit beendet es. Abhilfe: in einem Destruktor nicht in die Originale eines anderen Fire-Threads schreiben.
- Endet der Besitzer vorher, gibt es das Original nicht mehr, und `sync` liefert `undefined`.
- **`try sync`** fragt und nimmt in einem Schritt, damit von zwei Threads nie beide "frei" sehen. Beim Hauptprogramm zählt `g_sectBusy` die Threads, die eine Sektion halten oder auf eine warten
  (auch `sync global { }` und das Schreiben eines Globals); `sectionTryCount` setzt ihn mit einem Compare-and-Swap von 0 auf 1. Bei einem Fire-Thread ist es `ThreadRec.asked` unter dessen Sperre. Mit
  GIL genügen ein Blick und das Zählen, dazwischen läuft kein anderer Thread.

## 5. Exceptions über Thread-Grenzen

- **`resume()` darf ausschließlich vom werfenden Thread selbst aufgerufen
  werden.** Die Continuation (Frames/Scope/IP) ist Ausführungszustand
  *eines bestimmten* Threads - ein anderer darf ihn nie ändern.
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

- Kein `catch` fängt es: ein `leave` kann **nicht** von normalen `catch`/`catch(e)`-Blöcken *innerhalb* des
  Threads gefangen werden - sonst würde ein harmloser, generischer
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
  Thread verlässt den Code direkt, auch mitten in einer Property, einem
  Destruktor oder einer Operator-Überladung (dort wird das geordnete Abwickeln
  nachgeholt, sobald die Verschachtelung zurück ist).
- **Prüfpunkte:** Signale (`terminate`, die zugestellte Exception eines Fire-Threads) werden nicht vor jeder Instruktion geprüft, sondern an den
  sicheren Punkten - Rücksprung einer Schleife, Aufruf, nach einem nativen Aufruf und beim `leave`/`terminate` selbst. Eine Exception aus
  einem anderen Thread in einen laufenden Thread zu werfen ist nicht möglich.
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
- **Eigentum:** die Exception gehört unterwegs niemandem
  (wie ein Rückgabewert). Der Thread (oder der Auftrag von `fire global`/
  `fire on`) wird erst vollständig abgebaut - seine Scopes, sein globaler
  Scope, die Destruktoren auch der `handover`-Objekte -, dann geht sie an den
  Main-Thread; was ihr gehört reist mit, ihre Strings als Kopien für den
  Main-Thread (wie bei `await on`). Der Handler besitzt sie wie ein
  `catch`-Block in seinem eigenen Scope: sie stirbt mit ihm, mit Destruktor;
  `kept = take e` nimmt sie heraus, `kept = e` zeigt danach auf ein totes
  Objekt (`DestroyedException`). Referenzen der Exception auf Objekte des
  Threads, die nicht ihr gehören, sind im Handler tot (die Objekte gingen mit
  dem Thread).
- Der Handler läuft auf dem Main-Thread (nicht auf einem separaten
  Koordinations-Thread) - dadurch entsteht kein Konflikt mit der
  `resume()`-Regel aus Abschnitt 5: das Exception-Objekt ist an dieser
  Stelle bereits eine Kopie ohne Resumability, ein `resume()`-Versuch im
  Handler bekommt denselben "nicht mehr fortsetzbar"-Fehler wie überall
  sonst nach einem Grenzübertritt - kein Sonderfall nötig.
- **Kein passender `catch threads(...)` registriert**: das ganze Programm
  bricht ab, wie bei einer unbehandelten Exception im Main-Thread:
  Meldung, Abbau der offenen Scopes und der Globals mit ihren
  Destruktoren, die Exception stirbt zuletzt, Exitcode 1. Danach
  ruft das Programm keinen Handler mehr: was die anderen
  Threads - die jetzt wie bei `terminate(1)` gehen, ihre `finally`-Blöcke
  laufen - noch schicken, wird gemeldet und mit Destruktor zerstört; dasselbe
  gilt, wenn ein Handler selbst wirft. Eine Ausnahme, die beim Programmende
  von keinem Handler genommen wurde (`terminate`, `leave`), wird ebenfalls
  gemeldet und zerstört, Exitcode 1.
- **`terminate` und `catch threads`:** läuft das Programm wegen `terminate`
  aus, geht die Ausnahme eines Threads, der beim Verlassen wirft (ein
  `finally`, das `throw` ruft), trotzdem an den Handler; der Handler (und der
  Abbau der Ausnahme) läuft mit abgeschalteten Signalen (`g_leaving`), das
  `terminate` unterbricht ihn nicht.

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
  überall auslösbar sein. Der aufrufende Thread geht - wie bei `leave` -
  **sofort**, auch wenn ein anderer Thread `terminate` schon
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
  2. Nach dem Ende als Exitcode des Programms ([VM_C](VM_C.md)).

## 7. Globale Variablen

Die globalen Variablen gehören dem **Hauptprogramm**. Fire-Threads arbeiten nach dem **DoEvents-Prinzip** mit ihnen - es gibt
keinen Snapshot und keine Kopie:

- **Lesen direkt.** Ein Fire-Thread liest Globals live (auch Felder von Objekten, Array-Elemente, statische Felder), geschützt durch einen
  gemeinsamen Lock (mit GIL durch das Warten aus 4.5): läuft gerade ein `sync global { }` eines anderen Threads, wartet das Lesen auf dessen Ende. Beim ersten `fire` wird alles, was die Globals erreicht (Objekte samt Besitz, Felder, Arrays, statische Felder), in den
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
  keine Thread-Anweisungen - der Compiler bestimmt es: `readsOnly`), läuft im Thread wie die
  Lesezugriffe, die sie macht (`list[i]`, `table.Get(i)`): was sie unterwegs ändert, ist wieder ein Auftrag oder eine Sektion für sich.
- **Das Hauptprogramm in einem Native:** ruft es eine native Funktion eines Pakets auf und gibt ihr kein Objekt, Array oder keinen Puffer des
  geteilten Bereichs, ist es für die Dauer des Aufrufs „unterwegs“ (nativ `fire_awayBegin`/`fire_awayEnd` um den Aufruf, VM `vm_pkg.c`): ein Thread, der lesen will, nimmt seinen Platz an der Sperre der Globals, eine Sektion nimmt sich der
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
  zurück, bevor er auf die der Globals wartet (ein Callback des Natives in fire-Code). Ein Strang hält immer nur die Sperre eines Pakets: ruft der Callback eines Natives ein
  anderes Paket, geht die erste Sperre so lange weg (`pkgEnter`). In einem Debug-Build (mit der GIL) wartet das Hauptprogramm für
  die Dauer eines Natives, kommt danach aber sofort dran. Die VM serialisiert die Aufrufe je Paketbibliothek (ein Mutex je Bibliothek).
- **Was ein Thread aus dem geteilten Bereich liest, nimmt er** (nativ; wie `taking`, nur ohne Kopie): eine Zahl ist ohnehin eine Kopie; ein String
  oder ein Lambda aus einer globalen Variablen, einem statischen Feld, einem Feld eines geteilten Objekts oder einem Element eines geteilten Arrays
  bekommt beim Lesen - unter der Leseseite - einen eigenen Zähler des Threads (`FIRE_DOM_LOAD`, `FIRE_DOM_TAKE` in `fire_rt.h`), den sein
  Temporär-Pool bis zum Ende des Scopes hält. Der Text eines Strings ändert sich nie, geteilt ist nur der Zähler, und der ist für alles, was im
  geteilten Bereich steht, atomar (`R_SHARED`, gesetzt von dem, der es dort ablegt). Gibt der Thread danach die Leseseite ab (sicherer Punkt, Native)
  und ersetzt das Hauptprogramm oder eine Sektion den Wert, bleibt der gelesene gültig (`U.Pair(G.name, U.Slow())`). Ein Objekt oder Array bleibt ein Handle, das jeder Zugriff unter der Leseseite neu prüft. Das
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
  | `safepoints` (Standard) | der **Rücksprung einer Schleife** (nach jedem Durchlauf von `while`/`do`/`for`/`foreach`), **`Sleep`** (auch `Sleep(0)`), die **Wartefunktionen** (`WaitFor`, `WaitForString`, während sie warten), `sync globals`, Programmende |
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
  ändern - wer das nicht will, nimmt `sleep` oder `sync`. Umsetzung: `pollLoop`/`mainPoll(waiting)`/`g_globalJobs`/`g_noSyncDepth` in fire_rt.h;
  der Compiler setzt `SetAutoSync <modus>` an den Programmanfang (0 = sync, 1 = safepoints, 2 = sleep; nur wenn nicht `safepoints`).
- **Callbacks von fremden Threads** (z.B. ein Seriell-Ereignis, die Handler von `IO.FileWatcher`) werden dem Hauptprogramm eingereiht und dort mit den echten Globals
  ausgeführt - automatisch (wie `#globaljobs` sagt) oder bei `sync globals`. Nach dem Ende des Hauptprogramms läuft keiner mehr: Callbacks, die dann noch eingereiht
  sind, verfallen.

### 7.0 Objekte und Arrays des Bereichs: Lebensdauer

In fire_rt.h: `SlotEntry.dom`, `leafAlive`, `FIRE_DOM_STALE`, `FIRE_SELF_LOST`.

Ein Objekt oder Array des geteilten Bereichs (auch die Arrays von Listen und Dictionaries der Globals, Arrays von Zahlen wie von Werten) liest ein
Fire-Thread unter der Leseseite der Sperre der Globals. **Garantiert:** sein Speicher wird nie freigegeben, solange ein Thread zwischen der Prüfung
und dem Zugriff ist; zerstört das Hauptprogramm (oder eine Sektion) es, wirft der nächste Zugriff jedes Threads die `DestroyedException`, ein
Zugriff, der schon lief, endet auf dem alten Wert. Ein String oder Lambda, den der Thread vorher daraus gelesen hat, gehört ihm (eigener Zähler).

- **Die Markierung im Slot.** Die Slot-Tabelle wird nie freigegeben; jeder Eintrag trägt neben der Generation die Markierung des Bereichs (gesetzt
  mit dem Flag 64, gelöscht, wenn der Slot einen neuen Wert bekommt oder der Wert in einen Thread wandert). `leafAlive` nimmt für einen markierten
  Slot **zuerst** die Leseseite und vergleicht **dann** die Generation - umgekehrt könnte das Hauptprogramm dazwischen freigeben.
- **Warum das reicht:** Was zum Bereich gehört, gibt nur frei, wer die Schreibseite hält - das Hauptprogramm, solange es läuft, eine Sektion allein.
  Ein Thread, der die Leseseite hält, sieht also lebendig, was lebendig bleibt, bis zu seinem nächsten sicheren Punkt (dort gibt er sie ab). Keine
  Gräber wie bei den Puffern: deren Elemente liest ein Thread ohne Sperre.
- **Was über einen sicheren Punkt hinaus als lebendig galt, wird neu geprüft:** die C-Helfer eines typisierten Arrays in einer Schleife nach dem
  Rücksprung, wenn sich der Bereich geändert haben kann (`FIRE_DOM_STALE`: ein Thread, der die Leseseite abgegeben hat; das Hauptprogramm nach einer
  Sektion oder einem Auftrag, `g_domChanges`); `self` einer Methode nach dem sicheren Punkt ihres Eintritts (`FIRE_SELF_LOST`); `self` nach einem
  Rücksprung.
- **Kosten:** ein Programm ohne Threads ist Befehl für Befehl dasselbe. Mit Threads lädt `leafAlive` ein Byte mehr aus demselben Eintrag.
- **Offen:** Schleifen der Runtime, die fire-Code rufen, während sie ein Array halten (ein Callback von `Sort`, ein Native, das zurückruft); Zeiger
  auf Felder (`ref o.f`) eines Objekts des Bereichs; mit `#performance` wird nichts geprüft.

### 7.1 Globale Puffer: geteilter Speicher

In fire_rt.h: `bufRetire`, `FIRE_BUF_LD`/`FIRE_BUF_ST`; für Benutzer: [Threads and actors](../language/15-threads-and-actors.md), "Global buffers: shared memory".

Ein **Puffer** (`byte[]`, `word[]`) des geteilten Bereichs - in einer globalen Variablen oder einem statischen Feld, in einem Feld eines Objekts der
Globals, als Element eines ihrer Arrays oder Listen - ist **geteilter Speicher** wie ein Speicherblock mehrerer Threads in C. Für seine **Elemente**
gilt die Regel der Sektionen nicht:

- **Elemente ohne Sperre und ohne Sektion.** Jeder Thread liest und schreibt sie direkt: keine Leseseite der Sperre der Globals, keine Sektion, kein
  Auftrag, keine Ausnahme, weil der Thread ihn nicht besitzt (nativ liest `bufOf` das Flag nicht; `sharedValue` ist für Puffer immer falsch, die
  Schreibpfade nehmen für Puffer keine Sektion).
- **Garantiert: Speichersicherheit.** Grenzen werden geprüft wie immer; der Speicher eines Puffers wird nie freigegeben oder wiederverwendet, solange
  ein Thread noch mitten in einem Zugriff darauf sein kann. Nativ ohne GIL: zerstört das Hauptprogramm (oder eine Sektion) einen solchen Puffer,
  während Fire-Threads laufen, ist er sofort tot (neue Generation des Handles: der nächste Zugriff überall ist die `DestroyedException`), sein
  Speicher aber ein **Grab** der Epochen der verliehenen frozen Objekte (`g_lentGraves`, `lentReclaim`): freigegeben, wenn jeder Fire-Strang (alle sind
  Leser, `lentJoin` in `threadRecBegin`) seitdem einen sicheren Punkt passiert hat oder wartet. Ein Zugriff ist Prüfung der Generation und Zugriff
  ohne sicheren Punkt dazwischen; ein Strang meldet seine Epoche alle 4096 sicheren Punkte und bei jedem Warten (drei atomare Operationen). Ein
  Elementzugriff kostet nichts zusätzlich. Betroffen sind nur Puffer, die das Hauptprogramm zerstört, und solche mit dem Flag des geteilten
  Bereichs (oder solange verliehene frozen Objekte leben); die eigenen Puffer eines Threads gehen sofort. Mit der GIL (also in der VM) liest niemand, während der Zerstörer
  läuft: sofort frei.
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
  Geprüft mit `forge conformance native --sanitize thread` (die Stackwechsel der Tasks und der Vorrat der kleinen Objekte sind dabei an). Er
  hängt an `__SANITIZE_THREAD__`: wer es abschaltet, lässt TSan die Stackwechsel nicht sehen, und das Programm stürzt darin ab.
- **Zeichenketten und Lambdas, die den Thread wechseln:** ihr Zähler ist nicht atomar. Eine Zeichenkette wird darum kopiert (`strCross`), auch die in
  einem Objekt, das mitgeht (`replyCrossTree`: Antworten, Nachrichten an Aktoren, `handover`, Kanäle); ein Lambda bleibt dasselbe und zählt von da an
  atomar (`refShare`), denn der Absender gibt seine Zählungen noch zurück, wenn der andere es schon hat (Fall 6972).
- Puffer, die ein Thread selbst besitzt, mit `taking` (Kopie) oder `handover` bekam: unverändert seine. Ein Puffer des Bereichs kann ein Thread nicht
  per `handover` weitergeben (er besitzt ihn nicht).

## 8. Die Syntax und ihre Übersetzung

- **`catch threads(...)`** und **`catch terminate(v)`** stehen nur auf der obersten Ebene des Programms: in einem Block hieße `catch` ohne `try`, dass es den Block erweitert.
- **`fire MethodA(args)`** ist Schreibweise für einen `fire`-Block: `this` und jedes Argument werden gebunden wie `taking`-Erfassungen, der Rumpf besteht aus dem einen Aufruf.
- **Namen im `fire`-Block**: jede Variable des Hauptprogramms ist unter ihrem Namen sichtbar - lesend direkt, schreibend über Sektionen (Abschnitt 7). Eine Erfassung
  (`taking`, `with`, `handover`) mit demselben Namen verdeckt sie. **`#noshadow`** (eine Anweisung auf der obersten Ebene, gilt für das ganze Programm) nimmt die Sicht auf die
  Globals weg: im Block gibt es dann nur die Erfassungen.
- **`return`** in einem `fire`-Block ist ein Fehler (keine Rückgabewerte, Abschnitt 1).
