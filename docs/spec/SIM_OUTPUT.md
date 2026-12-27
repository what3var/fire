# Entwurf: das Panel "Simulation"

**Stand: Entwurf vom 27.12.2026, nichts davon ist gebaut.** Grundlage ist der Abschnitt "Sim-Output" des Besitzers in [DECISIONS](../DECISIONS.md)
("Automation: Publish- und Build-Skripte, ..."). Die Bilder sind eine Attrappe (`docs/images/src/sim-output`), gezeichnet mit `ui` und fxml. Fragen an den Besitzer: [Abschnitt 9](#9-fragen-an-den-besitzer).

![Das Panel, während das Programm läuft: links Programm und Geräte, rechts der Aufbau](../images/sim-output-dark.png)

## 1. Kurzfassung

* **Ein eigenes Panel "Simulation"**, kein Canvas und keine zweite Ansicht des Schaltplans. Es zeigt einen **Aufbau**: Schaltungen, ihre Verbindungen zu den Geräten und die Objekte mit Platz und Größe.
* Der Aufbau ist **eine Datei `*.fsim` in `automation/`**, neben den Biscuits für die Simulation. Beide haben dort die Build-Action "Automation" und kommen nie in das gebaute Programm.
* **Verbunden wird Pin mit Port**: ein Pin eines simulierten Geräts mit einem benannten Ein- oder Ausgang eines Biscuits (`Ampel.Rot`). Diese Ein- und Ausgänge gibt es schon.
* **Die Schaltung läuft in spark**, nicht im Programm. Sie folgt der Uhr des Programms und hält mit ihm an. VM und native Programme benutzen dieselbe Leitung.
* Schalter und Taster gibt es als Bauteil schon, ihnen fehlt nur das Aussehen. Zuerst zu bauen sind **Multimeter und Oszilloskop mit Anschlüssen** und eine **7-Segment-Anzeige aus LEDs**; danach Tastenfeld, Textanzeige, Motor und Servo.

## 2. Was da ist, was fehlt

| | Da | Fehlt |
|---|---|---|
| Schaltung | Löser mit eigenem Thread im Kern, Tempo, `CircuitView`, benannte Ein- und Ausgänge (`ports`) in der `.biscuit` | ein Anschluss im Kern, der Ereignisse mit Zeitstempel nimmt |
| Geräte in der Schaltung | `GpioLine`, `I2cAdc`, `I2cDac`, `SpiShiftOut`, `SpiShiftIn`; `RunAlongside` lässt die Schaltung **im Programm** mitlaufen | dieselben Teile, wenn die Schaltung in spark läuft |
| Programm → spark | die VM meldet Pegel und PWM-Anteil des Chips `sim` und Pakete von GPIO, I2C, SPI, USB (Geräte-Host, Handle -2) | Zeitstempel, Richtung und Pull der Pins, PWM-Frequenz; native Programme |
| spark → Programm | nichts für simulierte Chips | Pegel, Register und Antworten setzen |
| Geräteliste | Kästchen je Pin, PWM in %, letzte Nachricht, Paketverfolgung | verbinden, trennen, ziehen |
| Panels | Erweiterungen bringen Panels mit; `when` kennt nur `editor == ...` | "zeigen, während das Programm läuft" |

Zwei offene Punkte der [ROADMAP_IDE](../ROADMAP_IDE.md#geräte) (native Programme zeigen, Eingänge aus spark treiben) werden hier mit erledigt.

## 3. Panel, Canvas oder Schaltplan

| Wunsch | Eigenes Panel | Canvas (`.xmd`) | Schaltplan (`CircuitView`) |
|---|---|---|---|
| sieht aus wie echte Bauteile | ja | nur mit fremden Elementen im Markdown | nein, Symbole |
| verschieben, teils vergrößern | ja, Regeln je Objekt | ja, aber alles beliebig | die Lage bestimmt die Verdrahtung |
| mehrere Schaltungen und Geräte zusammen | ja | ja | nein, eine Schaltung |
| bedienen, ohne etwas zu verstellen | eigener Modus | Auswahl, Text und Zeichnen sind im Weg | geht heute schon |
| Mapping | Pin auf Port, Tabelle dazu | müsste als Text im Markdown stehen | nur für die eigene Schaltung |
| Aufwand | mittel | mittel, dazu Sonderfälle in Undo und Speichern | klein, verfehlt aber den ersten Wunsch |

**Empfehlung: das eigene Panel.** Die Sorge "zu wuselig" trifft auf den Canvas zu: er ist ein Dokument, und jede laufende Anzeige wäre dort eine Ausnahme. Später kann ein Canvas einen Aufbau mit `src=Ampel.fsim` nur anzeigen.

### Die Datei

```json
{
  "format": 1,
  "circuits": [ { "name": "Ampel", "file": "Ampel.biscuit" }, { "name": "Anzeige", "file": "Anzeige.biscuit" } ],
  "links": [
    { "pin": "gpio:sim/17", "port": "Ampel.Rot" },
    { "pin": "gpio:sim/7", "port": "Ampel.Taster" },
    { "pin": "gpio:sim/0-3", "port": "Anzeige.Ziffer0-3", "supply": "5V" }
  ],
  "objects": [
    { "show": "Ampel.D1", "at": [ 20, 20 ], "caption": "Rot" },
    { "show": "Ampel.Scope1", "at": [ 20, 178 ], "size": [ 480, 296 ] },
    { "show": "serial:COM3", "as": "log", "at": [ 524, 494 ], "size": [ 342, 92 ] }
  ]
}
```

* Ein Eintrag je Zeile, feste Reihenfolge: ein verschobenes Objekt ist im Diff eine Zeile. Unbekannte Felder bleiben erhalten.
* **Nicht in der `.biscuit`**: dieselbe Schaltung kann in zwei Aufbauten stehen, und ein Aufbau fasst mehrere zusammen. Ein Element `GpioLine` in einer Schaltung bleibt gültig: es steht als feste Verbindung in der Tabelle und wird im Schaltplan geändert.
* **Die Biscuits dafür werden nicht übersetzt**; spark liest sie zur Laufzeit als Schaltplan. Das passt zu "Nur biscuits brauchen wir wohl nicht" bei der Action Automation: die Skripte bekommen keine Klassen aus ihnen.
  Auch ein Biscuit des Projekts mit der Action "Build" darf im Aufbau stehen.
* **Mehrere Aufbauten** je Projekt sind mehrere Dateien; die Liste links in der Leiste wählt. In einer Solution stehen dort die aller Projekte (`Ampel (Steuerung)`), vorgewählt ist der zuletzt benutzte des Startprojekts. Die Wahl
  merkt sich der Arbeitsbereich, nicht die Datei. Je Lauf arbeitet ein Aufbau.

## 4. Verbinden

![Die Tabelle der Verbindungen neben der Schaltung mit ihren Ein- und Ausgängen](../images/sim-output-links.png)

| Art | Gerät → Schaltung | Schaltung → Gerät |
|---|---|---|
| **Pegel** (`gpio:sim/17`) | 0 V oder Versorgung über 25 Ω, nur solange der Pin Ausgang ist | über der halben Versorgung wird der Pin 1, mit 10 % Hysterese, damit ein langsames Signal nicht flattert |
| **Gruppe** (`gpio:sim/0-3`) | Bit n an Port n (`Ziffer0` bis `Ziffer3`); ein Schreibvorgang des Programms ändert alle zum selben Zeitpunkt | ebenso |
| **PWM** | Frequenz und Anteil, siehe [Abschnitt 5](#5-die-zeit) | wird nicht gemessen: der Pin sieht Flanken |
| **Analog** | `I2cDac`: `i2c:sim/0x60/Out0` | `I2cAdc`: `i2c:sim/0x48/In0`, die Zahl liegt als Register im Programm bereit. Eigene ADC-Pins hat `gpio` nicht; kommen sie, sind sie derselbe Fall |
| **I2C, SPI** | Register, Bytes an `Q0` bis `Q7` oder an eine Anzeige | Register, Bytes von `D0` bis `D7` |
| **Seriell, USB** | nur als Geräteobjekt (Status, Protokoll); Text auf Spannungen abzubilden ist keine Sache der Schaltung | - |

* **Richtung.** Was der Pin gerade ist, sagt das Programm (`Output`, `Input`, `Pwm`), der Port hat seine Richtung aus der `.biscuit`. Passt beides nicht zusammen, gibt es eine Warnung, keine Sperre: ein Pin darf die Richtung wechseln (Tastenfeld).
* **Pull-up, Pull-down** sind 45 kΩ gegen Versorgung oder Masse in der Schaltung. So wirkt ein Taster gegen Masse wie auf dem Board, und ein Eingang ohne Pull, den nichts treibt, wird als "offen" gezeigt.
* **Pegel.** Je Gerät eine Versorgung (Vorgabe 3,3 V), je Verbindung änderbar. Liegen mehr als 0,3 V darüber am Pin, warnt die Zeile; ein Board nähme Schaden.
* **Konflikte.** Ein Ausgang des Programms darf an mehrere Schaltungen gehen. Treiben Programm und Schaltung denselben Pin verschieden, begrenzen die 25 Ω den Strom, der Pin bekommt den Pegel, der sich ergibt, und die Zeile wird rot ("Kurzschluss: Pin 17 und Ampel.Taster").
  Treiben zwei Schaltungen einen Eingang, gewinnt die 0, wie heute beim Chip `sim`. `Gpio.Sim.Drive` und `Wire` im Programm gehen vor; auch das steht in der Zeile.
* **Fehlendes geht nie verloren.** Fehlt das Gerät, wartet die Zeile grau. Fehlt der Port, bleibt sie rot stehen und schlägt den Port am selben Element-Pin vor (F2 ordnet neu zu). Benennt man einen Port, ein Element oder die Datei in spark um, ziehen
  die `.fsim` des Projekts mit.

**Von Hand, von beiden Seiten:**

* *Von der Schaltung:* Rechtsklick auf einen Pin des Schaltplans > **Mit Gerät verbinden** > Gerät > Pin. Hat der Pin noch keinen Port, entsteht einer (wie heute bei "Make Pin an Input/Output of the Circuit").
* *Vom Gerät:* Rechtsklick auf einen Pin in "Geräte" > **Verbinden mit** > Schaltung > Port; dort auch **Verbindung lösen** und am Gerät **Alle Verbindungen lösen**. Ein verbundener Pin hat einen Strich unter dem Kästchen, der Tooltip nennt den Port.
* *Ziehen:* Kästchen auf einen Port im Schaltplan oder eine Zeile der Tabelle, und umgekehrt. Mehrere gewählte Kästchen ziehen eine Gruppe.
* *Tabelle:* Doppelklick ändert Pin, Port oder Pegel, `Entf` trennt. Strg+Z macht alles rückgängig.
* **Schnell beginnen:** am Pin **LED anschließen** oder **Taster anschließen**. spark legt ein Biscuit in `automation/` an oder ergänzt es (Vorwiderstand 220 Ω und LED; Taster gegen Masse), verbindet und stellt das Objekt in den Aufbau. So gibt es nur ein Modell, und niemand zeichnet für eine LED einen Schaltplan.

## 5. Die Zeit

**Wo die Schaltung läuft.** In spark, im Thread des Kerns, wie im Schaltplan-Editor. Die Alternative ist `RunAlongside` im Programm: genauer, aber die Schaltung müsste in das Programm gelinkt werden, bremste es und stünde ohne Bedienung still,
sobald ein Haltepunkt trifft. Für Tests und schnelle Rückkopplung bleibt dieser Weg.

**Die Leitung.** Eine zweite Verbindung zum vorhandenen Geräte-Host (gleicher Port, gleiches Token), auf der beide Seiten senden, ohne auf Antworten zu warten. Eine Nachricht trägt Zeit, Gerät, Leitung und Wert: Richtung und Pull, Pegel, PWM (Frequenz, Anteil), Register,
Bytes; zurück Pegel, Register, SPI-Antwort. Die Zeit ist die monotone Uhr des Rechners, die beide Prozesse haben. Dieselbe C-Datei steckt in der VM und in nativen Debug-Builds für den Desktop; ohne `FIRE_DEVICE_HOST` und in Release tut sie nichts.

**Ablauf.** Die Schaltung läuft dem Programm **20 ms hinterher** und setzt jedes Ereignis an seinen Zeitpunkt. Dadurch stimmen die Abstände auf dem Oszilloskop, auch wenn Nachrichten stoßweise kommen. Ein Tastendruck kommt nach 20 bis 40 ms im Programm an. Eingänge liest das Programm aus
seinem eigenen Chip, ein `Read()` wartet also nie; Flanken gehen wie heute an `TakeEdge`, `WaitEdge` und `OnEdge`.

| | Regel |
|---|---|
| **PWM** | gemeldet werden Frequenz und Anteil, nie Flanken; der Kern erzeugt die Flanken selbst. Hat eine Periode weniger als 20 Zeitschritte, speist er den Mittelwert ein, und das Panel sagt es. LEDs und Lampen zeigen die über ein Bild gemittelte Helligkeit |
| **Zeitschritt** | der der Schaltung; Vorgabe 20 µs für neue in `automation/`. Kommt der Rechner nicht mit, verdoppelt ihn der Kern wie heute (bis 64-fach) |
| **Schnelles Umschalten** | Ziel: 20 000 Ereignisse je Sekunde. Darüber wird je Pin und Zeitschritt nur der letzte Pegel übertragen, das Panel meldet "zusammengefasst" |
| **Anzeige** | höchstens 30 Bilder je Sekunde, nur geänderte Objekte; Zahlen der Instrumente 5-mal je Sekunde |
| **Kosten** | etwa 2 µs je Schritt bei 40 Unbekannten ([Circuits](../circuits/README.md)), also rund 10 % eines Kerns bei 20 µs. Je Schaltung ein Thread. Ist das Panel verdeckt, wird nicht gezeichnet, aber weiter gerechnet |

**Was nicht geht:** Rückkopplung unter etwa 40 ms (ein bitweise gelesener Sensor, eine gemessene RC-Zeit); das Programm sieht dann alte Pegel. Später möglich ist ein **Gleichschritt**: `Read()` eines verbundenen Eingangs wartet, bis die Schaltung bis zu diesem
Zeitpunkt gerechnet hat. Dafür braucht der Empfang in spark einen eigenen Thread, denn heute antwortet spark nur einmal je Zyklus seiner Oberfläche. I2C- und SPI-Teile trifft das kaum: sie antworten aus Registern, die im Programm liegen.

**Haltepunkt, Schritt, Pause.** Die Uhr der Schaltung ist die Laufzeit des Programms **ohne die Pausen**:

* Hält das Programm, rechnet die Schaltung bis zum letzten Ereignis fertig und hält auch. Scope und Kondensatoren bleiben, wie sie waren.
* Ein Einzelschritt lässt sie so lange laufen wie das Programm, mindestens einen Zeitschritt: nach `led.Write(true)` leuchtet die LED sofort.
* **Bedienen geht auch im Halt.** Jede Änderung rechnet die Schaltung 5 ms weiter, das Ergebnis sieht das Programm nach dem Fortsetzen. Ein Taster muss dafür unten bleiben: Umschalt+Klick rastet ihn ein.
* Der Wähler **Bei Halt: mit anhalten / weiterlaufen** in der Leiste ändert das. "Weiterlaufen" ist näher an echter Hardware, macht aber jede Messung über einen Haltepunkt wertlos.
* Endet das Programm, bleibt der letzte Stand blass stehen. Ohne Programm lässt sich der Aufbau mit einem Knopf der Leiste allein laufen lassen; Pins ohne Treiber sind dann offen.

## 6. Die Objekte

![Hell, angehalten, im Bearbeiten-Modus: das Oszilloskop ist gewählt](../images/sim-output-light.png)

Für alle: Name und Verbindung stehen darunter (abschaltbar), der Tooltip nennt Spannung und Strom, ein Doppelklick im Bearbeiten-Modus springt zum Element im Schaltplan. **Fest** heißt: Größe nur über den Zoom des Panels. Trefferflächen sind auf Touch mindestens 40 px groß.
Farbe ist nie das einzige Zeichen: auch der Tooltip sagt `Rot: an, 9,1 mA`.

### Die vom Besitzer genannten

| Objekt | Aussehen, Zustände | Größe | Maus und Touch | Tastatur (mit Fokus) | verlinkt |
|---|---|---|---|---|---|
| **Schalter** | Kipphebel auf Blechplatte, `I`/`0`; mit mehreren Stellungen ein Drehschalter | fest | Klick kippt; Drehschalter: Klick auf die Stellung, Rad | Leertaste, Pfeile | `Switch`, `Switch2`, `LogicInput` |
| **Taster** | 12-mm-Taster mit runder Kappe, Farbe wählbar; gedrückt tiefer, mit Ring | fest | halten; Umschalt+Klick rastet; mehrere Finger zugleich | Leertaste halten; eigene Taste je Taster (`1`), solange das Panel den Fokus hat | `Switch` mit `momentary` |
| **Potentiometer** | Drehknopf, Skala 0 bis 10, Wert in Ω | fest | senkrecht oder im Kreis ziehen, Umschalt fein, Rad; Doppelklick: Wert eintippen | Pfeile 1 %, Bild 10 %, Pos1/Ende | `Potentiometer` (mit seiner Gruppe) |
| **LED** | 5-mm-LED in ihrer Farbe, Helligkeit nach Strom; über dem doppelten Nennstrom ein Warnzeichen | fest | - | - | `Led` |
| **Lampe** | Glühbirne mit Faden, glimmt nach | fest, 2 Größen | - | - | `Lamp` |
| **7-Segment** | Gehäuse mit 1 bis 8 Ziffern, Punkt oder Doppelpunkt | Höhe; Breite folgt | - | - | `SevenSegment`, auch mehrere als eine Anzeige |
| **Multimeter** | Handgerät mit LCD, Drehschalter, Buchsen; `OL` bei Überlauf | fest, 2 Größen | Drehschalter V=, V~, Ω, A= | Pfeile | `Multimeter`, `Probe` |
| **Oszilloskop** | Gerät mit Schirm, 2 Kanälen, Messzeile; RUN/STOP | frei, ab 320 x 200; unter 420 Breite ohne Knöpfe | Knöpfe drehen; Schirm ziehen verschiebt, Rad ändert die Zeit | Leertaste RUN/STOP, `+`/`-` Zeit | `Scope`, `Oscilloscope` |
| **Gerät** | Karte mit Zustand; **Status** (Pins, Register) oder **Protokoll** (letzte Nachrichten, `>>`/`<<`) | frei, ab 160 x 60 | im Kopf umschalten, Doppelklick öffnet das Terminal | - | jedes Gerät der Geräteliste |

### Abgleich: alle sichtbaren Bauteile

Durchgesehen sind alle Elemente von `Circuits.Symbols.Catalog()` und die simulierten Geräte von `gpio`, `i2c`, `spi`, `usb`, `audio`, `wifi` und `devices`. Die Stufen stehen in [Abschnitt 8](#8-bauplan); **fett**: in der Attrappe zu sehen.

| Teil | Vorhanden | Sinnvoll im Panel | Zeigt | Bedienung | Stufe |
|---|---|---|---|---|---|
| **Schalter**, **Taster** | ja | ja | Stellung | kippen, drücken | S1 |
| Drehschalter, Umschalter (`Switch2`) | ja | ja | Stellung | Klick, Rad | S1 |
| Logik-Eingang (`LogicInput`) | ja | ja, als Schiebeschalter | 0/1 | Klick | S1 |
| Logik-Ausgang (`LogicOutput`) | ja | ja, als kleine Kontrollleuchte | 0/1 | - | S1 |
| **Potentiometer** | ja | ja | Stellung, Ω | drehen | S1 |
| **LED**, **Lampe** | ja | ja | Helligkeit | - | S1 |
| **7-Segment** | ja, nur Logikpegel | ja; `leds`-Modus fehlt | Ziffern | - | S1, S6 |
| **Oszilloskop** (`Scope`) | ja, ohne Anschlüsse | ja; auch als Spektrum und XY | Verlauf, Messwerte | Knöpfe, Rad | S1, S6 |
| Messpunkt (`Probe`) | ja | ja, als kleine Digitalanzeige | V, Effektivwert, Hz | - | S1 |
| **Multimeter** | nur Funktionen | ja | V, A, Ω | Drehschalter | S6 |
| **Temperaturfühler** (`Thermistor`) | ja | ja | °C | Schieber | S6 |
| **Lichtsensor** (`LightResistor`) | ja | ja | lx | Schieber | S6 |
| **Relais** (`Relay`, `RelayCoil`) | ja | ja | Anker, Kontakt | - | S6 |
| Sicherung (`Fuse`) | ja | ja | heil, durchgebrannt | Klick ersetzt sie | S6 |
| Netzteil (`Source`, `Rail` mit dc) | ja | ja, als Labornetzteil | V, A | Drehknopf, Aus | S6 |
| Funktionsgenerator (`Source`, `Rail`, `Sweep`) | ja | ja | Form, Hz, V | Knöpfe | S6 |
| **Lautsprecher, Summer** (`AudioOutput`) | ja; Summer als Bauteil fehlt | ja | Ton, Lautstärke; hörbar | Klick: stumm | S6 |
| Mikrofon (`AudioInput`) | ja | ja | Aussteuerung | Klick: stumm | S6 |
| Schieberegister (`SpiShiftOut`, `SpiShiftIn`) | ja | nur als Gerätekarte; sichtbar ist, was daran hängt | Byte | - | S7 |
| **ADC, DAC** (`I2cAdc`, `I2cDac`) | ja | ja, als Gerätekarte | Werte je Kanal | - | S7 |
| **Geräte** `gpio`, `i2c`, `spi`, `serial`, `loopback`, `usb` | ja | ja | Status, Protokoll | - | S3 |
| WLAN, Tongerät `sim` | ja, aber nicht in der Geräteliste | später, wenn sie dort stehen | Verbindung, Pegel | - | - |
| Röhren | ja | nein; Glimmen wäre nur Zierde, eine Messung leistet das Multimeter | - | - | - |
| Transformator, Quarz, Funkenstrecke, Memristor, Optokoppler, Leitung | ja | nein: nichts zu sehen oder zu bedienen | - | - | - |
| R, C, L, Dioden, Transistoren, Thyristoren, Verstärker, Gatter, Zähler, Timer | ja | nein: gehören in den Schaltplan | - | - | - |
| **Tastenfeld** 4 x 4, 4 x 3 | nein | ja | gedrückte Taste | drücken, Zifferntasten | S8 |
| **Textanzeige** 16 x 2, 20 x 4 (HD44780, auch über I2C) | nein | ja | Text, Cursor | - | S8 |
| Grafikanzeige 128 x 64 (SSD1306, I2C oder SPI) | nein | ja | Bild | - | S8 |
| **Motor, Lüfter** | nein | ja | Drehung, U/min | festhalten (Last) | S8 |
| Servo | nein | ja | Winkel | - | S8 |
| Schrittmotor | nein | ja | Winkel, Schritte | - | S8 |
| Drehgeber mit Taste | nein | ja | Stellung | Rad, ziehen, drücken | S8 |
| DIP-Schalter | nein | ja | Bits | Klick | S8 |
| RGB-LED, Balken aus LEDs, Matrix 8 x 8 (MAX7219) | nein | ja | Farbe, Bild | - | S8 |
| Bewegungsmelder, Türkontakt | nein | nein: ein Taster mit anderem Bild genügt | - | - | - |
| WS2812-Leuchtband, Ultraschall-Abstand | nein | erst mit Gleichschritt oder QEMU: sie leben von µs-Flanken | - | - | - |

### Was in `circuits` zuerst zu bauen ist

| Element | Zu tun | Elektrisches Modell |
|---|---|---|
| Schalter, Taster | Prellen (`bounce`, Vorgabe aus); Taster als eigener Eintrag der Palette, `normallyClosed` | zu 1 µΩ, offen nichts; mit Prellen einige Wechsel in 5 ms, fester Startwert |
| Potentiometer | logarithmische Kennlinie (`taper`) | zwei Widerstände |
| LED, Lampe | gemittelte Helligkeit aus dem Kern; Lampe 12 V 5 W als Vorgabe im Aufbau (heute 120 V, 100 W) | Diode; Wärme des Fadens |
| 7-Segment | Modus `leds` mit gemeinsamer Anode oder Kathode, nötig für Ziffern im Wechsel (Multiplex) | je Segment eine Diode |
| Multimeter | neues Element mit `+` und `COM` | V: 10 MΩ; A: 0,1 Ω in Reihe; Ω: 1 mA aus höchstens 3 V, Fehler unter Spannung |
| Oszilloskop | neues Element `Oscilloscope` mit zwei Eingängen und Masse; `Scope` bleibt | 1 MΩ je Eingang |
| Summer, Lautsprecher | Bauteil mit Widerstand; `AudioOutput` hängt mit 1 MΩ nur daran | 8 Ω, Piezo 20 nF; aktiver Summer mit eigenem Ton |
| Tastenfeld, DIP, Drehgeber | aus Schaltern | Matrix mit 8 Ports; Drehgeber: zwei um 90° versetzte Kontakte |
| Motor, Servo, Schrittmotor | neue Teile mit Drehzahl oder Winkel im Kern | Motor: R, L und Gegenspannung mit Trägheit; Servo: 1 bis 2 ms Puls ergibt 0 bis 180°; Schrittmotor: 2 Spulen |
| Text- und Grafikanzeige | Teile am simulierten I2C und SPI, die ihren Bildspeicher führen | nur Daten, fester Strom |

Schalten übersetzt die Schaltung neu; beim Drehen eines Potentiometers wird deshalb höchstens 30-mal je Sekunde gesetzt.

## 7. Bedienung in spark

* **Anlegen:** im Explorer *Add > Simulation...*, oder von selbst mit der ersten Verbindung (`automation/<Projekt>.fsim`). Doppelklick auf eine `.fsim` öffnet das Panel. Es sitzt rechts und lässt sich wie jedes andere andocken oder ablösen.
* **Hinzufügen:** Element aus dem Schaltplan oder Gerät aus "Geräte" auf das Panel ziehen; im Kontextmenü beider **In Simulation zeigen**; oder **Hinzufügen** in der Leiste: ein Dialog mit Suchfeld, allen Schaltungen und Geräten und Häkchen je Element,
  dazu *Alle sichtbaren Teile dieser Schaltung*.
* **Zwei Modi,** *Bedienen* und *Bearbeiten* (Knopf in der Leiste). Beim Start des Programms gilt Bedienen, danach wieder der vorige. In Bearbeiten: wählen, Rahmen aufziehen, verschieben (Raster 8, Alt ohne Raster), Pfeiltasten, Griffe, ausrichten;
  `Entf` nimmt das Objekt aus dem Aufbau, nicht aus der Schaltung. Alt+Ziehen verschiebt auch im Bedienen. Die Eigenschaften des gewählten Objekts stehen im Panel "Properties".
* **Von selbst zeigen.** Hat das Startprojekt einen Aufbau, kommt das Panel mit dem Start nach vorn und verschwindet am Ende, wenn es vorher zu war. Wer es während des Laufs schließt, bekommt es in diesem Lauf nicht wieder; ganz aus geht im Menü des Panels.
  Der Fokus bleibt im Editor. Die Schnittstelle der Erweiterungen bekommt dafür die Bedingung `"when": "running"`.
* **Speichern und Undo.** Der Aufbau hat einen eigenen Undo-Stapel (Lage, Größe, Objekte, Verbindungen). Gespeichert wird mit Strg+S, *Save All* und vor jedem Start, wie bei anderen Dokumenten. Stellungen von Schaltern, Potis und Sensoren sind Laufzustand: sie bleiben im Arbeitsbereich, nicht in der Datei.
* **Zoom** mit Strg+Rad, die mittlere Taste zieht, *Einpassen* in der Leiste. Bei zu wenig Platz rollt das Panel; die Objekte ordnen sich nicht um.
* **Im Code:** `UI.CircuitFace` in `circuits.ui` zeichnet und bedient die Objekte, die Erweiterung `spark.simulation` ordnet sie an. So kann auch ein eigenes Programm ein Poti oder ein Multimeter zeigen.

## 8. Bauplan

Jede Stufe ist für sich brauchbar und lässt sich einzeln zusammenführen.

| | Inhalt | Aufwand | Tests |
|---|---|---|---|
| **S1** Objekte | `UI.CircuitFace` für die Teile mit S1 in der Tabelle; Beispielprogramm | M | Referenzbilder hell und dunkel, 100 und 150 %; Bedienung mit Maus und Tasten |
| **S2** Panel | `.fsim` lesen und schreiben, Erweiterung `spark.simulation`, Modi, Hinzufügen, Undo; die Schaltung läuft allein | L | Datei hin und zurück; Fenstertests in spark |
| **S3** Ausgänge | Leitung mit Zeitstempeln in der VM, Anschluss im Kern, PWM, Pull; Pin → Port über Kontextmenü; Halt und Schritt; von selbst zeigen; Gerätekarte | L | Kern: Ereignisse auf den Zeitschritt genau; am Haltepunkt steht die Zeit der Schaltung; 100 000 Wechsel ohne Verlust des letzten Pegels |
| **S4** Eingänge | Port → Pin, Flanken, Konflikte, Tabelle, Ziehen, Umbenennen, LED und Taster anschließen | L | Taster im Panel weckt `WaitEdge`; jede Konfliktregel; Umbenennen mit Undo |
| **S5** Nativ | dieselbe Leitung in Debug-Builds für Linux, Windows, macOS | M | die Fälle von S3 und S4 in beiden Engines gleich |
| **S6** Instrumente | Multimeter, Oszilloskop, `leds`-Anzeige, Prellen, Sensoren, Relais, Netzteil, Summer | L | Messwerte gegen gerechnete; 4 Ziffern im Multiplex |
| **S7** Busse | I2C- und SPI-Teile über die Leitung | M | Wert vom Poti über den ADC im Programm; SPI-Byte an der Anzeige |
| **S8** Neue Teile | Tastenfeld, Textanzeige, Motor und Servo zuerst; dann der Rest der Tabelle, jedes Teil einzeln | je S bis M | je Teil Modell, Bild, ein Programm in VM und nativ |
| **S9** Gleichschritt | nur wenn gebraucht | L | RC-Zeit im Programm gemessen, Fehler höchstens ein Zeitschritt |

Mit **S1 bis S4** ist der Wunsch für Programme in der VM erfüllt. Vom übrigen Konzept braucht das Panel nur die Build-Action "Automation" (S2). Bis sie da ist, schließt das Projekt den Ordner `automation/` vom Bau aus.

**Später QEMU.** Aufbau, Verbindungen und Objekte bleiben, neu ist die Quelle der Ereignisse: ein GPIO-, I2C- und SPI-Modell in einem lokalen QEMU spricht über ein `chardev` dieselbe Leitung statt des Chips `sim`; das Gerät heißt dann `gpio:qemu`. Die Uhr ist die
virtuelle Zeit von QEMU (`-icount`), die bei einem Halt im GDB-Stub von selbst steht; das macht auch den Gleichschritt einfach. PWM kommt dort als Flanken und muss gemessen werden. Echte Boards bleiben außen vor.

## 9. Fragen an den Besitzer

1. **Hält die Schaltung mit dem Programm an?** Empfehlung: ja, als Vorgabe; "weiterlaufen" ist wählbar.
2. **Eigene Datei `.fsim` in `automation/`** statt Angaben in der `.biscuit`? Empfehlung: ja, weil ein Aufbau mehrere Schaltungen und Geräte zusammenfasst.
3. **LED oder Taster direkt am Pin:** soll spark dafür selbst ein kleines Biscuit in `automation/` pflegen? Empfehlung: ja, statt einer zweiten Art Objekt ohne Schaltung.
4. **Genügen 20 bis 40 ms Verzögerung für Eingänge,** und kommt der Gleichschritt (S9) nur bei Bedarf? Empfehlung: ja; für schnelle Rückkopplung gibt es `RunAlongside`.
5. **Panel auch bei Start ohne Debuggen (Strg+F5) zeigen?** Empfehlung: ja, die Leitung ist dieselbe.
6. **Welche neuen Teile zuerst (S8)?** Empfehlung: Tastenfeld, Textanzeige, Motor, Servo.
