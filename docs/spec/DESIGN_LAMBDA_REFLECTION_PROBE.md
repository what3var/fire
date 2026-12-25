# Lambda-Ausdrücke, Reflection, Selektoren und `probe`: die Gründe

Die Regeln stehen in [SPEC](SPEC.md) (4.2.1 Lambda-Ausdrücke, 8.13 Reflection und Selektoren, 8.14 `probe`), die Befehle in [BYTECODE](BYTECODE.md), für Benutzer
[Probes and reflection](../language/16-probes-and-reflection.md). Diese Seite sagt, warum es so gebaut ist.

* **Lambdas kopieren einzelne Werte**, keine ganzen Scopes und keine geteilten Variablen. Eine Lambda, die ihren Ort überlebt, hängt so an nichts, was dort zerstört wird.
* **Reflection nimmt dieselben Wege wie normaler Code**: `private`, `readonly`, Einheiten, Setter und die Sektionen der Globals gelten auch für `Reflect.Set` und `Reflect.Call`. Die deklarierten
  Typnamen kommen nur ins Programm, wenn es Reflection benutzt.
* **Ein Selektor ist eine gewöhnliche Lambda** (`c => c.radius`) statt eines Namens als Text: der Compiler prüft den Namen, der Editor findet und benennt ihn um. Die Art steht am Parameter
  (`lambda member<Circle> selector`); er enthält dann das gewählte Mitglied (`Name`, `Get`, `Set`), nicht die Lambda. Es gibt vier Arten: `field`, `property`, `member`, `selector`. Umgewandelt wird
  beim Eintritt in die Funktion, wo auch die Zahl der Parameter geprüft wird; ein Rumpf, der keine reine Kette von Mitgliedern ist, ist ein Fehler.
* **Eine Probe hängt am Objekt**, nicht an der Variable: `probe a.b.prop` wertet `a.b` einmal aus. Sie meldet Schreibzugriffe auf genau dieses Mitglied, nicht Änderungen *in* einem Objekt
  (`obj.list.Add`); eine berechnete Property meldet nichts, wenn sich ihre Quelle ändert - dann das Feld proben.
* **`changing` läuft vor dem Schreiben** und kann mit `false` abbrechen (eine Ausnahme bricht ebenfalls ab), **`changed` danach** und nur bei einer Änderung. Beide laufen auf dem schreibenden Thread;
  für dasselbe Objekt und Mitglied feuert eine Probe nicht rekursiv.
* **Kosten** haben nur Objekte mit einer Probe: ihre Markierung schaltet die schnellen Pfade der Felder ab.
* `changed`, `changing` und `silence` sind Schlüsselwörter nur an ihrer Stelle: Programme dürfen sie als Namen benutzen.
