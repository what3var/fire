# Warum die VM ein Interpreter auf `fire_rt.h` ist

Die VM (`native/vm`) hat kein eigenes Wertmodell: sie läuft auf der Laufzeit der nativen Programme (`native/runtime/fire_rt.h`). Diese Seite hält die Gründe und die Regeln fest, die
daraus folgen; Kommentare im Code nennen sie als "VM_SPIKE point N". Wie die VM gebaut ist, steht in [VM_C](VM_C.md).

**Was dafür spricht:** Werte, Formatierung, Besitz, Ausnahmen, Threads und ihre Meldungen sind derselbe Code - VM und nativer Build können sich dort nicht unterscheiden. Jeder Opcode ist die
Funktion der Laufzeit, die der Generator für ihn aufruft; die schnellen Pfade (zwei Ints derselben Einheit) stehen im Interpreter noch einmal. **Was es kostet:** der native Build darf nichts dafür
bezahlen. Was die VM mehr weiß, liegt in ihren Seitentabellen (Klasse je Id, Inline-Caches je Codeposition), nicht in neuen Feldern von `Value`, dem Objektkopf, `FireClassDesc`, `Lam`, `OwnList` oder
`Handler`; was die Laufzeit für sie braucht, steht hinter `FIRE_VM`. **Wo das nicht reicht, verliert die VM** und bekommt ihren eigenen Weg.

1. **Rückrufe ohne Kontext.** Der Generator erzeugt je Klasse, Typargument, Einheit und Methode eine eigene C-Funktion; die VM kann zur Laufzeit keine Funktionen erzeugen. Ihre Wege: ein generischer
   Rückruf, wenn der Wert die Klasse nennt (Destruktor, `ToString`, Records); ein verstecktes letztes Capture bei Lambdas; ein fester Vorrat an Trampolinen (Umrechnungen von Einheiten, typisierte
   Arrays einer Klasse); sonst eine eigene Fassung der Funktion, die ihre Seitentabellen liest (Typargumente, Reflection, Proben).
2. **Die Konfiguration der Laufzeit steht beim Übersetzen fest.** Die VM nimmt die Obermenge (Ausnahmen, Threads, Reflection an). `#floatwidth` und `#intwidth` ändern Typen der Laufzeit: dafür gibt
   es je eine Variante der VM.
3. **Der Zustand der Laufzeit ist global** (Klassen, Einheiten, Handles, Handler). Programme laufen in einem Prozess nacheinander, nicht nebeneinander ([EMBED](EMBED.md)); nach jedem wird abgebaut
   bis auf null, und das nächste bekommt dieselben Ids.
4. **Einheiten und Enums** eines Programms werden beim Start die Tabellen der Laufzeit, wie bei einem Plugin.
5. **Ein Fehler der Laufzeit** (`fatal`) beendet das Skript, nicht den Prozess: `exitNow` ruft mit `FIRE_VM` zuerst `fire_vmExit`, das zum Starter des Skripts zurückspringt. Danach ist der Zustand halb
   fertig; der Starter setzt zurück, was er kennt. Was in einem abgebrochenen Zerstörungs-Batch lag, ist ein Leck - annehmbar für einen internen Fehler.
6. **Das Modell von `catch`** ist das der Laufzeit: der Block läuft auf der Wurfstelle, abgebaut wird danach. Darum gibt `resume` dort einfach einen Wert zurück, und ein Trace ist noch ganz da.
