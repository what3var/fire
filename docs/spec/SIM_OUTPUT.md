# Entwurf: die Simulation als Dokument

**Stand 27.12.2026: vom Besitzer gebilligt, mit drei Änderungen**, die eingearbeitet sind: Pull-ups und Pull-downs gehören zum Modell ([Abschnitt 4](#pull-ups-und-pull-downs)); verbunden und gezeigt wird nur beim Debuggen; die Simulation ist ein
Dokument-Tab, kein Panel ([Abschnitt 7](#7-bedienung-in-spark)). Seine Worte stehen in [DECISIONS](../DECISIONS.md) ("Automation: Publish- und Build-Skripte, ..."). Was gebaut ist, steht in [Abschnitt 8](#8-bauplan).
Die Bilder sind eine Attrappe (`docs/images/src/sim-output`), gezeichnet mit `ui` und fxml.

![Während das Programm läuft: der Code und die Simulation als Tabs in zwei Gruppen nebeneinander, darunter die Geräte](../images/sim-output-dark.png)

## 1. Kurzfassung

* **Ein eigenes Dokument "Simulation"**, kein Canvas und keine zweite Ansicht des Schaltplans. Es zeigt einen **Aufbau**: Schaltungen, ihre Verbindungen zu den Geräten und die Objekte mit Platz und Größe. Bearbeiten und Bedienen geschehen im selben Tab.
* Wenn das Debuggen beginnt, kommt der Tab einmal nach vorn. Ein Start ohne Debugger verbindet und zeigt nichts.
* Der Aufbau ist **eine Datei `*.fsim` in `automation/`**, neben den Biscuits für die Simulation. Beide haben dort die Build-Action "Automation" und kommen nie in das gebaute Programm.
* **Verbunden wird Pin mit Port**: ein Pin eines simulierten Geräts mit einem benannten Ein- oder Ausgang eines Biscuits (`Ampel.Rot`). Diese Ein- und Ausgänge gibt es schon. Pull-ups und Pull-downs, feste und die des Codes, sind Widerstände der Schaltung.
* **Die Schaltung läuft in spark**, nicht im Programm. Sie folgt der Uhr des Programms und hält mit ihm an. VM und native Programme benutzen dieselbe Leitung.
* Schalter und Taster gibt es als Bauteil schon, ihnen fehlt nur das Aussehen. Zuerst zu bauen sind **Multimeter und Oszilloskop mit Anschlüssen** und eine **7-Segment-Anzeige aus LEDs**; danach Tastenfeld, Textanzeige, Motor und Servo.

## 2. Was da ist, was fehlt

| | Da | Fehlt |
|---|---|---|
| Schaltung | Löser mit eigenem Thread im Kern, Tempo, `CircuitView`, benannte Ein- und Ausgänge (`ports`) in der `.biscuit` | ein Anschluss im Kern, der Ereignisse mit Zeitstempel nimmt |
| Geräte in der Schaltung | `GpioLine`, `I2cAdc`, `I2cDac`, `SpiShiftOut`, `SpiShiftIn`; `RunAlongside` lässt die Schaltung **im Programm** mitlaufen | dieselben Teile, wenn die Schaltung in spark läuft |
| Programm → spark | die VM meldet Pegel und PWM-Anteil des Chips `sim` und Pakete von GPIO, I2C, SPI, USB (Geräte-Host, Handle -2) | Zeitstempel, Richtung und Pull der Pins, PWM-Frequenz; native Programme |
| spark → Programm | nichts für simulierte Chips | Pegel, Register und Antworten setzen |
| Pulls | `Input(Gpio.Pull.Up)` wirkt im Chip `sim` | feste Pulls des Boards, Widerstandswerte, `GpioLine` beachtet Pulls nicht, "offen" ist nicht zu erkennen, Open-Drain |
| Geräteliste | Kästchen je Pin, PWM in %, letzte Nachricht, Paketverfolgung | verbinden, trennen, ziehen |
| Dokumente | Erweiterungen bringen Editoren mit; Tabs in Gruppen nebeneinander | "nach vorn holen, wenn das Debuggen beginnt" für Erweiterungen; Dateien des Debuggers nicht über die Simulation legen |

Zwei offene Punkte der [ROADMAP_IDE](../ROADMAP_IDE.md#geräte) (native Programme zeigen, Eingänge aus spark treiben) werden hier mit erledigt.

## 3. Eigener Editor, Canvas oder Schaltplan

| Wunsch | Eigener Editor (`.fsim`) | Canvas (`.xmd`) | Schaltplan (`CircuitView`) |
|---|---|---|---|
| sieht aus wie echte Bauteile | ja | nur mit fremden Elementen im Markdown | nein, Symbole |
| verschieben, teils vergrößern | ja, Regeln je Objekt | ja, aber alles beliebig | die Lage bestimmt die Verdrahtung |
| mehrere Schaltungen und Geräte zusammen | ja | ja | nein, eine Schaltung |
| bedienen, ohne etwas zu verstellen | eigener Modus | Auswahl, Text und Zeichnen sind im Weg | geht heute schon |
| Mapping | Pin auf Port, Tabelle dazu | müsste als Text im Markdown stehen | nur für die eigene Schaltung |
| Aufwand | mittel | mittel, dazu Sonderfälle in Undo und Speichern | klein, verfehlt aber den ersten Wunsch |

**Gewählt: der eigene Editor.** Die Sorge "zu wuselig" trifft auf den Canvas zu: er ist zum Zeichnen und Schreiben da, und jede laufende Anzeige wäre dort eine Ausnahme. Später kann ein Canvas einen Aufbau mit `src=Ampel.fsim` nur anzeigen.

### Die Datei

```json
{
  "format": 1,
  "circuits": [ { "name": "Ampel", "file": "Ampel.biscuit" }, { "name": "Anzeige", "file": "Anzeige.biscuit" } ],
  "devices": [
    { "device": "gpio:sim", "supply": "3.3V", "pull": "45kOhm", "fixed": { "2": "up 10kOhm", "15": "down 10kOhm" } }
  ],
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
* **Mehrere Aufbauten** je Projekt sind mehrere Dateien und mehrere Tabs. **Je Lauf arbeitet einer.** Gehört dem Startprojekt nur einer, ist er es; sonst der zuletzt benutzte. Der Knopf **Beim Debuggen benutzen** in der Leiste jedes Tabs wechselt, auch
  im Lauf; der arbeitende trägt ein Zeichen im Tab. Die Wahl merkt sich der Arbeitsbereich, nicht die Datei.

## 4. Verbinden

![Die Tabelle der Verbindungen neben der Schaltung mit ihren Ein- und Ausgängen](../images/sim-output-links.png)

| Art | Gerät → Schaltung | Schaltung → Gerät |
|---|---|---|
| **Pegel** (`gpio:sim/17`) | Ausgang: 0 V oder Versorgung über 25 Ω. Eingang: nur seine Pulls | über der halben Versorgung wird der Pin 1, mit 10 % Hysterese, damit ein langsames Signal nicht flattert |
| **Gruppe** (`gpio:sim/0-3`) | Bit n an Port n (`Ziffer0` bis `Ziffer3`); ein Schreibvorgang des Programms ändert alle zum selben Zeitpunkt | ebenso |
| **PWM** | Frequenz und Anteil, siehe [Abschnitt 5](#5-die-zeit) | wird nicht gemessen: der Pin sieht Flanken |
| **Analog** | `I2cDac`: `i2c:sim/0x60/Out0` | `I2cAdc`: `i2c:sim/0x48/In0`, die Zahl liegt als Register im Programm bereit. Eigene ADC-Pins hat `gpio` nicht; kommen sie, sind sie derselbe Fall |
| **I2C, SPI** | Register, Bytes an `Q0` bis `Q7` oder an eine Anzeige | Register, Bytes von `D0` bis `D7` |
| **Seriell, USB** | nur als Geräteobjekt (Status, Protokoll); Text auf Spannungen abzubilden ist keine Sache der Schaltung | - |

* **Richtung.** Was der Pin gerade ist, sagt das Programm (`Output`, `Input`, `Pwm`), der Port hat seine Richtung aus der `.biscuit`. Passt beides nicht zusammen, gibt es eine Warnung, keine Sperre: ein Pin darf die Richtung wechseln (Tastenfeld).
* **Pegel.** Je Gerät eine Versorgung (Vorgabe 3,3 V), je Verbindung änderbar. Liegen mehr als 0,3 V darüber am Pin, warnt die Zeile; ein Board nähme Schaden.
* **Konflikte.** Ein Ausgang des Programms darf an mehrere Schaltungen gehen. Treiben Programm und Schaltung denselben Pin verschieden, begrenzen die 25 Ω den Strom, der Pin bekommt den Pegel, der sich ergibt, und die Zeile wird rot ("Kurzschluss: Pin 17 und Ampel.Taster").
  Treiben zwei Schaltungen einen Eingang, gewinnt die 0, wie heute beim Chip `sim`. `Gpio.Sim.Drive` und `Wire` im Programm gehen vor; auch das steht in der Zeile.
* **Fehlendes geht nie verloren.** Fehlt das Gerät, wartet die Zeile grau. Fehlt der Port, bleibt sie rot stehen und schlägt den Port am selben Element-Pin vor (F2 ordnet neu zu). Benennt man einen Port, ein Element oder die Datei in spark um, ziehen
  die `.fsim` des Projekts mit.

### Pull-ups und Pull-downs

Ein Pin ist in der Schaltung, was er auf dem Board ist. Der Pull ist ein Widerstand gegen die Versorgung des Geräts oder gegen Masse:

| Pin | In der Schaltung | Liest das Programm ohne weitere Beschaltung |
|---|---|---|
| `Input(Gpio.Pull.Up)` | 45 kΩ gegen 3,3 V | 1 |
| `Input(Gpio.Pull.Down)` | 45 kΩ gegen Masse | 0 |
| `Input()` | nur ein fester Pull, wenn das Board einen hat; sonst nichts, der Pin ist **offen** | den festen Pull; offen: 0 wie heute, mit Hinweis |
| `Output()`, `Pwm()` | 25 Ω gegen 0 V oder 3,3 V, **kein** Pull des Codes; ein fester bleibt, fällt aber nicht ins Gewicht | seinen eigenen Pegel |
| Open-Drain | 0: 25 Ω gegen Masse. 1: losgelassen, es bleiben die Pulls des Codes und des Boards | den Pegel der Leitung |
| noch nicht eingerichtet | nur der feste Pull | - |

* **Feste Pulls** sind eine Eigenschaft des Geräts, nicht der Schaltung: im Aufbau unter `devices`, je Leitung Richtung und Wert, dazu Versorgung und Wert der eingebauten Pulls (`pull`). Zu wählen ist auch ein **Board**, dann kommen alle Werte aus einer Tabelle, zum
  Beispiel `"board": "esp8266"` (GPIO 0 und 2 mit 10 kΩ nach oben, 15 nach unten) oder `"raspberrypi"` (GPIO 2 und 3 mit 1,8 kΩ nach oben, für I2C). Einzelne Angaben unter `fixed` gehen vor. Zu ändern in den Eigenschaften des Geräts, auch mit
  Rechtsklick auf den Pin > **Fester Pull**.
* **Beide wirken zugleich**, als zwei Widerstände: `Pull.Up` im Code gegen feste 10 kΩ nach Masse ergibt 0,6 V, also 0. Genau diesen Fehler sieht man auf dem Board nur schwer; die Zeile warnt.
* **Zur Laufzeit** ist jede Einrichtung eines Pins ein Ereignis mit Zeitstempel (Richtung, Pull, Art des Ausgangs). Der Kern hat je Pin zwei Leitwerte und eine Quelle, die er dabei umstellt, ohne die Schaltung neu zu übersetzen. Ein Tastenfeld, dessen Zeilen reihum
  zwischen Ausgang und Eingang wechseln, bleibt so billig.
* **Offen** heißt: Ein Eingang, an dem kein Weg unter 10 MΩ zu einer Spannung führt. Kästchen und Zeile zeigen dann eine gestrichelte Umrandung und "offen: Pull oder Widerstand fehlt". Das Programm liest 0, damit jeder Lauf gleich ist; echte Hardware läse Zufall.
* **Ohne spark** gilt dasselbe: der Chip `sim` bekommt feste Pulls (`Gpio.Sim.Pull(line, Gpio.Pull.Up, 10kOhm)`, für Tests), `Gpio.Sim.Floating(line)` und den Pull einer Leitung zum Lesen; das Teil `GpioLine` legt die Widerstände in die Schaltung. Ohne Schaltung
  gewinnt der kleinere Widerstand, bei gleichen die 0 wie heute.
* **Open-Drain** kennt `gpio` noch nicht. Vorgeschlagen ist `Output(value, drive: Gpio.Drive.OpenDrain)`; Linux und die Boards können es. Bis dahin erkennt spark die übliche Umgehung (Ausgang 0, sonst Eingang) von selbst, denn sie sind zwei Ereignisse.

**Von Hand, von beiden Seiten:**

* *Von der Schaltung:* Rechtsklick auf einen Pin des Schaltplans > **Mit Gerät verbinden** > Gerät > Pin. Hat der Pin noch keinen Port, entsteht einer (wie heute bei "Make Pin an Input/Output of the Circuit").
* *Vom Gerät:* Rechtsklick auf einen Pin in "Geräte" > **Verbinden mit** > Schaltung > Port; dort auch **Verbindung lösen** und am Gerät **Alle Verbindungen lösen**. Ein verbundener Pin hat einen Strich unter dem Kästchen, der Tooltip nennt den Port.
* *Ziehen:* Kästchen auf einen Port im Schaltplan oder eine Zeile der Tabelle, und umgekehrt. Mehrere gewählte Kästchen ziehen eine Gruppe.
* *Tabelle:* Doppelklick ändert Pin, Port oder Pegel, `Entf` trennt. Strg+Z macht alles rückgängig.
* **Schnell beginnen:** am Pin **LED anschließen** oder **Taster anschließen**. spark legt ein Biscuit in `automation/` an oder ergänzt es, verbindet und stellt das Objekt in den Aufbau. So gibt es nur ein Modell, und niemand zeichnet für eine LED einen Schaltplan.
  Was entsteht, richtet sich nach dem Pin:

  | Pin | Taster anschließen | LED anschließen |
  |---|---|---|
  | Pull-up (Code oder fest) | Taster gegen Masse; gedrückt liest das Programm 0 | nicht angeboten: der Pin ist ein Eingang |
  | Pull-down (Code oder fest) | Taster gegen 3,3 V; gedrückt 1 | nicht angeboten |
  | Eingang ohne Pull | Taster gegen Masse **und 10 kΩ gegen 3,3 V**; die Statuszeile sagt es und nennt `Pull.Up` als Ersatz | nicht angeboten |
  | Ausgang, PWM | mit Rückfrage: ein Taster an einem Ausgang ist ein Kurzschluss | 220 Ω und LED gegen Masse |
  | Open-Drain | wie Pull-up; ohne Pull mit 10 kΩ | 220 Ω und LED von 3,3 V zum Pin; sie leuchtet bei 0 |
  | nicht bekannt (das Programm lief noch nicht) | wie "ohne Pull": 10 kΩ sind stärker als die eingebauten 45 kΩ, der Taster geht also mit jedem Pull des Codes | wie Ausgang |

  Bekannt ist ein Pin aus dem laufenden oder dem letzten Lauf. Ändert der Code später den Pull, bleibt die Schaltung, wie sie ist; passt sie nicht mehr (Taster gegen Masse an einem Pull-down: gedrückt und losgelassen 0), warnt die Zeile und bietet das Umhängen an.

## 5. Die Zeit

**Wo die Schaltung läuft.** In spark, im Thread des Kerns, wie im Schaltplan-Editor. Die Alternative ist `RunAlongside` im Programm: genauer, aber die Schaltung müsste in das Programm gelinkt werden, bremste es und stünde ohne Bedienung still,
sobald ein Haltepunkt trifft. Für Tests und schnelle Rückkopplung bleibt dieser Weg.

**Die Leitung.** Eine zweite Verbindung zum vorhandenen Geräte-Host (gleicher Port, gleiches Token), auf der beide Seiten senden, ohne auf Antworten zu warten. Eine Nachricht trägt Zeit, Gerät, Leitung und Wert: Richtung, Pull und Art des Ausgangs, Pegel, PWM (Frequenz, Anteil), Register,
Bytes; zurück Pegel, Register, SPI-Antwort. Die Zeit ist die monotone Uhr des Rechners, die beide Prozesse haben. Dieselbe C-Datei steckt in der VM und in nativen Debug-Builds für den Desktop; ohne `FIRE_DEVICE_HOST`, in Release und beim Start ohne Debugger tut sie nichts: nur ein Lauf unter dem Debugger meldet sich an.

**Ablauf.** Die Schaltung läuft dem Programm **20 ms hinterher** und setzt jedes Ereignis an seinen Zeitpunkt. Dadurch stimmen die Abstände auf dem Oszilloskop, auch wenn Nachrichten stoßweise kommen. Ein Tastendruck kommt nach 20 bis 40 ms im Programm an. Eingänge liest das Programm aus
seinem eigenen Chip, ein `Read()` wartet also nie; Flanken gehen wie heute an `TakeEdge`, `WaitEdge` und `OnEdge`.

| | Regel |
|---|---|
| **PWM** | gemeldet werden Frequenz und Anteil, nie Flanken; der Kern erzeugt die Flanken selbst. Hat eine Periode weniger als 20 Zeitschritte, speist er den Mittelwert ein, und das Dokument sagt es. LEDs und Lampen zeigen die über ein Bild gemittelte Helligkeit |
| **Zeitschritt** | der der Schaltung; Vorgabe 20 µs für neue in `automation/`. Kommt der Rechner nicht mit, verdoppelt ihn der Kern wie heute (bis 64-fach) |
| **Schnelles Umschalten** | Ziel: 20 000 Ereignisse je Sekunde. Darüber wird je Pin und Zeitschritt nur der letzte Pegel übertragen, das Dokument meldet "zusammengefasst" |
| **Anzeige** | höchstens 30 Bilder je Sekunde, nur geänderte Objekte; Zahlen der Instrumente 5-mal je Sekunde |
| **Kosten** | etwa 2 µs je Schritt bei 40 Unbekannten ([Circuits](../circuits/README.md)), also rund 10 % eines Kerns bei 20 µs. Je Schaltung ein Thread. Ist der Tab verdeckt, wird nicht gezeichnet, aber weiter gerechnet |

**Was nicht geht:** Rückkopplung unter etwa 40 ms (ein bitweise gelesener Sensor, eine gemessene RC-Zeit); das Programm sieht dann alte Pegel. Dafür gibt es den **Gleichschritt** (S9), der ausgeschaltet ist, bis man ihn einschaltet: `Read()` eines verbundenen Eingangs wartet, bis die Schaltung bis zu diesem
Zeitpunkt gerechnet hat. I2C- und SPI-Teile trifft das kaum: sie antworten aus Registern, die im Programm liegen.

**Haltepunkt, Schritt, Pause.** Die Uhr der Schaltung ist die Laufzeit des Programms **ohne die Pausen**:

* Hält das Programm, rechnet die Schaltung bis zum letzten Ereignis fertig und hält auch. Scope und Kondensatoren bleiben, wie sie waren.
* Ein Einzelschritt lässt sie so lange laufen wie das Programm, mindestens einen Zeitschritt: nach `led.Write(true)` leuchtet die LED sofort.
* **Bedienen geht auch im Halt.** Jede Änderung rechnet die Schaltung 5 ms weiter, das Ergebnis sieht das Programm nach dem Fortsetzen. Ein Taster muss dafür unten bleiben: Umschalt+Klick rastet ihn ein.
* Der Wähler **Bei Halt: mit anhalten / weiterlaufen** in der Leiste ändert das. "Weiterlaufen" ist näher an echter Hardware, macht aber jede Messung über einen Haltepunkt wertlos.
* Endet das Programm, bleibt der letzte Stand blass stehen. Ohne Programm lässt sich der Aufbau mit einem Knopf der Leiste allein laufen lassen; Pins ohne Treiber sind dann offen.

## 6. Die Objekte

![Hell, angehalten, im Bearbeiten-Modus: das Oszilloskop ist gewählt](../images/sim-output-light.png)

Für alle: Name und Verbindung stehen darunter (abschaltbar), der Tooltip nennt Spannung und Strom, ein Doppelklick im Bearbeiten-Modus springt zum Element im Schaltplan. **Fest** heißt: Größe nur über den Zoom des Dokuments. Trefferflächen sind auf Touch mindestens 40 px groß.
Farbe ist nie das einzige Zeichen: auch der Tooltip sagt `Rot: an, 9,1 mA`.

### Die vom Besitzer genannten

| Objekt | Aussehen, Zustände | Größe | Maus und Touch | Tastatur (mit Fokus) | verlinkt |
|---|---|---|---|---|---|
| **Schalter** | Kipphebel auf Blechplatte, `I`/`0`; mit mehreren Stellungen ein Drehschalter | fest | Klick kippt; Drehschalter: Klick auf die Stellung, Rad | Leertaste, Pfeile | `Switch`, `Switch2`, `LogicInput` |
| **Taster** | 12-mm-Taster mit runder Kappe, Farbe wählbar; gedrückt tiefer, mit Ring | fest | halten; Umschalt+Klick rastet; mehrere Finger zugleich | Leertaste halten; eigene Taste je Taster (`1`), solange die Simulation den Fokus hat | `Switch` mit `momentary` |
| **Potentiometer** | Drehknopf, Skala 0 bis 10, Wert in Ω | fest | senkrecht oder im Kreis ziehen, Umschalt fein, Rad; Doppelklick: Wert eintippen | Pfeile 1 %, Bild 10 %, Pos1/Ende | `Potentiometer` (mit seiner Gruppe) |
| **LED** | 5-mm-LED in ihrer Farbe, Helligkeit nach Strom; über dem doppelten Nennstrom ein Warnzeichen | fest | - | - | `Led` |
| **Lampe** | Glühbirne mit Faden, glimmt nach | fest, 2 Größen | - | - | `Lamp` |
| **7-Segment** | Gehäuse mit 1 bis 8 Ziffern, Punkt oder Doppelpunkt | Höhe; Breite folgt | - | - | `SevenSegment`, auch mehrere als eine Anzeige |
| **Multimeter** | Handgerät mit LCD, Drehschalter, Buchsen; `OL` bei Überlauf | fest, 2 Größen | Drehschalter V=, V~, Ω, A= | Pfeile | `Multimeter`, `Probe` |
| **Oszilloskop** | Gerät mit Schirm, 2 Kanälen, Messzeile; RUN/STOP | frei, ab 320 x 200; unter 420 Breite ohne Knöpfe | Knöpfe drehen; Schirm ziehen verschiebt, Rad ändert die Zeit | Leertaste RUN/STOP, `+`/`-` Zeit | `Scope`, `Oscilloscope` |
| **Gerät** | Karte mit Zustand; **Status** (Pins, Register) oder **Protokoll** (letzte Nachrichten, `>>`/`<<`) | frei, ab 160 x 60 | im Kopf umschalten, Doppelklick öffnet das Terminal | - | jedes Gerät der Geräteliste |

### Abgleich: alle sichtbaren Bauteile

Durchgesehen sind alle Elemente von `Circuits.Symbols.Catalog()` und die simulierten Geräte von `gpio`, `i2c`, `spi`, `usb`, `audio`, `wifi` und `devices`. Die Stufen stehen in [Abschnitt 8](#8-bauplan); **fett**: in der Attrappe zu sehen.

| Teil | Vorhanden | Sinnvoll hier | Zeigt | Bedienung | Stufe |
|---|---|---|---|---|---|
| **Schalter**, **Taster** | ja | ja | Stellung | kippen, drücken | S1 |
| Drehschalter, Umschalter (`Switch2`) | ja | ja | Stellung | Klick, Rad | S1 |
| Logik-Eingang (`LogicInput`) | ja | ja, als Schiebeschalter | 0/1 | Klick | S1 |
| Logik-Ausgang (`LogicOutput`) | ja | ja, als kleine Kontrollleuchte | 0/1 | - | S1 |
| **Potentiometer** | ja | ja | Stellung, Ω | drehen | S1 |
| **LED**, **Lampe** | ja | ja | Helligkeit | - | S1 |
| **7-Segment** | ja, mit Logikpegeln oder aus LEDs | ja | Ziffern | - | S1, S6 |
| **Oszilloskop** (`Scope`, `Oscilloscope`) | ja, ohne Anschlüsse und mit | ja; auch als Spektrum und XY | Verlauf, Messwerte | Knöpfe, Rad | S1, S6 |
| Messpunkt (`Probe`) | ja | ja, als kleine Digitalanzeige | V, Effektivwert, Hz | - | S1 |
| **Multimeter** | ja | ja | V, A, Ω | Drehschalter | S6 |
| **Temperaturfühler** (`Thermistor`) | ja | ja | °C | Schieber | S6 |
| **Lichtsensor** (`LightResistor`) | ja | ja | lx | Schieber | S6 |
| **Relais** (`Relay`, `RelayCoil`) | ja | ja | Anker, Kontakt | - | S6 |
| Sicherung (`Fuse`) | ja | ja | heil, durchgebrannt | Klick ersetzt sie | S6 |
| Netzteil (`Source`, `Rail` mit dc) | ja | ja, als Labornetzteil | V, A | Drehknopf, Aus | S6 |
| Funktionsgenerator (`Source`, `Rail`, `Sweep`) | ja | ja | Form, Hz, V | Knöpfe | S6 |
| **Lautsprecher, Summer** (`AudioOutput`, `Buzzer`) | ja | ja | Ton, Lautstärke; hörbar | Klick: stumm | S6 |
| Mikrofon (`AudioInput`) | ja | ja | Aussteuerung | Klick: stumm | S6 |
| Schieberegister (`SpiShiftOut`, `SpiShiftIn`) | ja | nur als Gerätekarte; sichtbar ist, was daran hängt | Byte | - | S7 |
| **ADC, DAC** (`I2cAdc`, `I2cDac`) | ja | ja, als Gerätekarte | Werte je Kanal | - | S7 |
| **Geräte** `gpio`, `i2c`, `spi`, `serial`, `loopback`, `usb` | ja | ja | Status, Protokoll | - | S3 |
| WLAN, Tongerät `sim` | ja, aber nicht in der Geräteliste | später, wenn sie dort stehen | Verbindung, Pegel | - | - |
| Röhren | ja | nein; Glimmen wäre nur Zierde, eine Messung leistet das Multimeter | - | - | - |
| Transformator, Quarz, Funkenstrecke, Memristor, Optokoppler, Leitung | ja | nein: nichts zu sehen oder zu bedienen | - | - | - |
| R, C, L, Dioden, Transistoren, Thyristoren, Verstärker, Gatter, Zähler, Timer | ja | nein: gehören in den Schaltplan | - | - | - |
| **Tastenfeld** 4 x 4, 4 x 3 | ja (S8) | ja | gedrückte Taste | drücken, Zifferntasten | S8 |
| **Textanzeige** 16 x 2, 20 x 4 (HD44780, auch über I2C) | ja (S8) | ja | Text, Cursor | - | S8 |
| **Grafikanzeige** 128 x 64, 128 x 32 (SSD1306, über I2C oder 4 Leitungen) | ja (S8) | ja | Bild | - | S8 |
| **Motor, Lüfter** | ja (S8) | ja | Drehung, U/min | festhalten (Last) | S8 |
| Servo | ja (S8) | ja | Winkel | - | S8 |
| **Schrittmotor** | ja (S8) | ja | Winkel, Schritte | - | S8 |
| **Drehgeber** mit Taste | ja (S8) | ja | Stellung | Rad, ziehen, drücken | S8 |
| **DIP-Schalter** | ja (S8) | ja | Bits | Klick, Zifferntasten | S8 |
| **RGB-LED, Balken** aus LEDs, **Matrix** 8 x 8 (MAX7219, auch über SPI) | ja (S8) | ja | Farbe, Bild | - | S8 |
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

* **Ein Dokument wie jedes andere.** Im Explorer *Add > Simulation...*, oder von selbst mit der ersten Verbindung (`automation/<Projekt>.fsim`). Ein Doppelklick auf eine `.fsim` öffnet ihren Tab; er lässt sich anheften, schließen, in eine andere Gruppe ziehen, und spark
  merkt sich seinen Platz. **Neben den Code stellen** in der Leiste macht daraus eine zweite Gruppe (Gruppen nebeneinander oder übereinander kann spark schon: Tab an den Rand ziehen oder *New group* im Menü des Tabs). Das ist der Platz, für den die Bilder gemacht sind.
* **Hinzufügen:** Element aus dem Schaltplan oder Gerät aus "Geräte" auf das Dokument ziehen; im Kontextmenü beider **In Simulation zeigen**; oder **Hinzufügen** in der Leiste: ein Dialog mit Suchfeld, allen Schaltungen und Geräten und Häkchen je Element,
  dazu *Alle sichtbaren Teile dieser Schaltung*.
* **Zwei Modi,** *Bedienen* und *Bearbeiten* (Knopf in der Leiste). Beim Beginn des Debuggens gilt Bedienen, danach wieder der vorige. In Bearbeiten: wählen, Rahmen aufziehen, verschieben (Raster 8, Alt ohne Raster), Pfeiltasten, Griffe, ausrichten;
  `Entf` nimmt das Objekt aus dem Aufbau, nicht aus der Schaltung. Alt+Ziehen verschiebt auch im Bedienen. Die Eigenschaften des gewählten Objekts stehen im Panel "Properties".
* **Speichern und Undo.** Der Aufbau hat einen eigenen Undo-Stapel (Lage, Größe, Objekte, Verbindungen). Gespeichert wird mit Strg+S, *Save All* und vor jedem Start, wie bei anderen Dokumenten. Stellungen von Schaltern, Potis und Sensoren sind Laufzustand: sie bleiben im Arbeitsbereich, nicht in der Datei.
* **Zoom** mit Strg+Rad, die mittlere Taste zieht, *Einpassen* in der Leiste. Bei zu wenig Platz rollt das Dokument; die Objekte ordnen sich nicht um.
* **Im Code:** `UI.CircuitFace` in `circuits.ui` zeichnet und bedient die Objekte, die Erweiterung `spark.simulation` ordnet sie an. So kann auch ein eigenes Programm ein Poti oder ein Multimeter zeigen.

### Wann der Tab nach vorn kommt

Die Regel des Besitzers: **einmal, wenn das Debuggen beginnt, danach von selbst nie wieder in diesem Lauf.** Der Fokus bleibt immer, wo er ist.

| Anlass | Was geschieht |
|---|---|
| **Das Debuggen beginnt** | Hat das Startprojekt einen Aufbau, kommt sein Tab in seiner Gruppe nach vorn. Ist er zu, öffnet er sich dort, wo er zuletzt war, beim ersten Mal in der aktiven Gruppe. Bei mehreren Aufbauten kommt nur der arbeitende; andere offene bleiben, wo sie sind |
| **Haltepunkt, Schritt, Ausnahme** | Der Code kommt nach vorn, wie heute, und der Tab der Simulation wird nicht beachtet. Das stört nicht: im Halt steht auch die Simulation |
| ... die Simulation steht woanders (eigene Gruppe, geteilt, abgelöst) | Sie bleibt einfach sichtbar. Damit das stimmt, öffnet der Debugger eine noch nicht offene Datei nie in ihrer Gruppe, sondern in der zuletzt benutzten anderen; in derselben Gruppe wie der Code gilt die Zeile darüber |
| **Fortsetzen (F5)** | Nichts: der Code bleibt vorn. Die Simulation holt man mit einem Klick auf ihren Tab oder Strg+Tab |
| **Der Benutzer wählt einen anderen Tab** oder schließt die Simulation | Nichts: spark holt sie in diesem Lauf nicht mehr |
| **Das Debuggen endet** | Kein Tab wechselt. Die Simulation bleibt offen, mit dem letzten Stand, blass |
| **Start ohne Debugger** | Nichts. Es gibt keine Verbindung, und die Leiste eines offenen Tabs sagt "nur beim Debuggen verbunden" |

Abschalten lässt sich das Holen im Menü des Tabs (**Beim Debuggen nach vorn holen**), je Aufbau, gemerkt im Arbeitsbereich. Für Erweiterungen wird daraus eine Angabe am Editor (`"bringToFront": "debugging"`), damit nicht nur diese eine sie benutzen kann.

## 8. Bauplan

Jede Stufe ist für sich brauchbar und lässt sich einzeln zusammenführen.

| | Inhalt | Aufwand | Tests |
|---|---|---|---|
| **S1** Objekte | `UI.CircuitFace` für die Teile mit S1 in der Tabelle; Beispielprogramm | M | Referenzbilder hell und dunkel, 100 und 150 %; Bedienung mit Maus und Tasten |
| **S2** Dokument | `.fsim` lesen und schreiben, Erweiterung `spark.simulation`, Modi, Hinzufügen, Undo; die Schaltung läuft allein | L | Datei hin und zurück; Fenstertests in spark |
| **S3** Ausgänge | Leitung mit Zeitstempeln in der VM, Anschluss im Kern, PWM; Pulls (des Codes, feste, Boards) und Open-Drain in `gpio`, Kern und `GpioLine`; Pin → Port über Kontextmenü; Halt und Schritt; nach vorn holen; Gerätekarte | L | Kern: Ereignisse auf den Zeitschritt genau; am Haltepunkt steht die Zeit der Schaltung; 100 000 Wechsel ohne Verlust des letzten Pegels; jede Zeile der Tabelle der Pulls, auch im Wechsel; jede Zeile der Tabelle "nach vorn" |
| **S4** Eingänge | Port → Pin, Flanken, Konflikte, Tabelle, Ziehen, Umbenennen, LED und Taster anschließen | L | Taster in der Simulation weckt `WaitEdge`; jede Konfliktregel; Umbenennen mit Undo |
| **S5** Nativ | dieselbe Leitung in Debug-Builds für Linux, Windows, macOS | M | die Fälle von S3 und S4 in beiden Engines gleich |
| **S6** Instrumente | Multimeter, Oszilloskop, `leds`-Anzeige, Sensoren, Relais, Netzteil, Summer | L | Messwerte gegen gerechnete; 4 Ziffern im Multiplex |
| **S7** Busse | I2C- und SPI-Teile über die Leitung | M | Wert vom Poti über den ADC im Programm; SPI-Byte an der Anzeige |
| **S8** Neue Teile | Tastenfeld, Textanzeige, Motor und Servo zuerst; dann der Rest der Tabelle, jedes Teil einzeln | je S bis M | je Teil Modell, Bild, ein Programm in VM und nativ |
| **S9** Gleichschritt | auf Wunsch eingeschaltet: `Read()` eines verbundenen Eingangs wartet auf die Schaltungen | L | RC-Zeit im Programm gemessen, Fehler höchstens ein Zeitschritt |

**S1 ist gebaut** (27.12.2026): [`UI.CircuitFace`](../circuits/README.md#parts-as-they-look-uicircuitface) in `packages/circuits.ui`, auch als Element der `.fxml`; das Beispiel `samples/Circuits/FrontPanel` ([Bild](../images/circuit-faces-dark.png)). Dazu in `circuits`:
Prellen, `normallyClosed`, der Taster in der Palette, `taper`, `Led.Glow` (Mittel über 30 ms) und `Schematic.Operate`, das ein Teil bewegt, ohne es neu zu machen. Drei Punkte weichen vom Entwurf ab:

* Das Oszilloskop zeigt **einen Kanal** über der Zeit. Zwei Kanäle, Spektrum und XY kommen mit dem Element `Oscilloscope` in S6.
* Logikteile verloren ihren Zustand, sobald irgendwo ein Schalter bewegt wurde: ein Zähler begann bei 0. Sie behalten ihn jetzt bis zum Zurücksetzen.
* Ein weiterer Finger bedient ein eigenes Teil. Dafür haben die Elemente von `ui` neue Methoden (`TakesFingers`, `FingerDown`, `KeyUp`).

**S2 ist gebaut** (27.12.2026): die Erweiterung [`spark.simulation`](../tools/spark.md#the-simulation) (`tools/spark/ext/simulation`), im Explorer *Add simulation...*, im Schaltplan **Show in Simulation**
([dunkel](../images/spark-simulation-dark.png), [hell](../images/spark-simulation-light.png)); das Beispiel `samples/Circuits/FrontPanel` hat einen Aufbau. Abweichungen und Ergänzungen:

* Ein Objekt kann auch `key` (Taste) und `color` (Farbe) haben.
* Aus dem Schaltplan kommt ein Element über das Kontextmenü oder den Dialog *Add*, noch nicht durch Ziehen.
* Der Aufbau liest die **gespeicherte** Schaltung. Steht sie mit Änderungen offen, sagt *Show in Simulation*, dass sie erst gespeichert werden muss.
* Die Stellungen stehen in den Einstellungen von spark, je Datei, nicht im Arbeitsbereich: auch eine einzeln geöffnete `.fsim` behält sie.
* Die Leiste hat *Pause* und *Reset*. Ein verdeckter Tab hält seine Schaltung an.
* `devices`, `links` und Objekte für Geräte bleiben in der Datei erhalten; ein Geräteobjekt ist bis S3 ein leerer Rahmen mit Hinweis.

**S3 ist gebaut** (27.12.2026): Die Pins eines Programms, das in der VM unter dem Debugger läuft, treiben die Schaltungen des Aufbaus ([Bedienung](../tools/spark.md#the-pins-of-a-program), [im Lauf](../images/spark-simulation-debug-dark.png),
[am Haltepunkt](../images/spark-simulation-breakpoint.png)); das Beispiel ist `samples/Circuits/TrafficLight`. Die Leitung steht in [VM_C](VM_C.md#leitung-zur-simulation), im Kern sind es `Circuits.PinLink` und `Circuits.LinkedPin`.
Die Tabelle der Verbindungen, das Ziehen aus dem Devices-Panel, das Umhängen und die Anzeige der Konflikte kamen schon hier statt in S4. Abweichungen und Ergänzungen:

* Eine Verbindung kann mehrere Pins in einer Liste haben: `gpio:sim/5,6,13,19` an `Street.D0-3`.
* Schneller als etwa 25 000 Änderungen je Sekunde fallen Zwischenstände weg, nie der letzte Pegel.
* PWM setzt die Schaltung selbst in Flanken um, jede mit dem genauen Anteil am Zeitschritt; eine Periode unter 20 Schritten geht als Mittelwert ein.
* Die Zeit des Programms steht, sobald **ein** Thread im Debugger steht.
* Im Halt zeigt eine LED den Strom dieses Augenblicks, damit ein Pin, der kurz vor dem Halt gesetzt wurde, sofort leuchtet. Eine gedimmte behält ihr Mittel (`Led.Flickers`).
* Nach dem Ende des Programms bleibt der letzte Zustand blass stehen: das Ende wird gemeldet, bevor die Pins freigegeben werden.
* Eine geschlossene Simulation öffnet sich in der aktiven Gruppe. Welche von mehreren arbeitet, bestimmt der Knopf *Use When Debugging*; der Tab trägt keine Markierung.

**Gemessen** (VM, 4 Kerne, die zugleich mit anderen Arbeiten ausgelastet waren; spark ohne Fenster, in Software gezeichnet; Last in Prozent eines Kerns):

| Programm | empfangen je Sekunde | VM | Empfang in spark | spark insgesamt | zu spät für ihren Zeitschritt |
|---|---|---|---|---|---|
| keines, nur die Seite läuft | - | - | - | 49 % | - |
| die Ampel | 42 | 0,4 % | 2,6 % | 47 % | 0 von 425 |
| Ziel 1000 Wechsel je Sekunde | 527 | 2,3 % | 3,6 % | 53 % | 0 von 5134 |
| Ziel 10 000 Wechsel je Sekunde | 5052 | 5,6 % | 7,4 % | 50 % | 11 von 51 313, höchstens 1,9 ms |
| so schnell es geht | 12 299 | 31 % | 14 % | 34 % | 41 563 von 129 153, höchstens 34 ms |

Die Last in spark kam also vom Rechnen und Zeichnen der Seite, nicht von der Leitung; seit S4 ist sie klein (unten). Ein Programm mit 200 000 Wechseln braucht mit der Leitung 1,2 s (16 802 Meldungen, der Rest zusammengefasst), ohne sie 22 s: dann meldet es jeden Wechsel einzeln an das Devices-Panel und wartet auf die Antwort.

**S4 ist gebaut** (27.12.2026): Das Programm hört die Schaltung. In `samples/Circuits/TrafficLight` lässt ein Taster die Fußgänger gehen, ein Regler sagt, wie lange. Was gilt:

* Ein Eingang wird 1 über 55 % der Versorgung und 0 unter 45 %; dazwischen bleibt er, wie er war. Die Flanke hat den Zeitpunkt der Schaltung, `WaitEdge` und `OnEdge` sehen sie.
* Alle Pulls sind Widerstände der Schaltung: die des Programms (45 kOhm), die des Boards und gezeichnete. Hält nichts den Pin (mehr als 10 MOhm nach außen), sagen es Tabelle und Devices-Panel, und das Programm liest 0. Ein Kondensator, auch der einer LED, gilt als Halt.
* Hält die Schaltung einen Ausgang auf dem anderen Pegel, liest das Programm diesen, und die Tabelle nennt den Kurzschluss. Führt ein Taster dorthin, wohin auch der Pull zieht, sagt sie, dass er nichts bewirkt.
* Ein analoger Eingang ist ein Wandler am simulierten I2C-Bus: `i2c:sim/0x48/In0` an einen Ausgang der Schaltung. Kanal k steht im Register k (bis 8 Bit) oder in 2k und 2k+1 (bis 16 Bit, das hohe Byte zuerst), höchstens 100 Werte je Sekunde. Referenz und Bits stehen in den Eigenschaften.
* *LED anschließen* und *Taster anschließen* im Menü eines Pins legen die Schaltung nach Abschnitt 4 in `automation/Pins.biscuit` an oder ergänzen sie. Verbindung, Objekt und Datei sind ein Undo-Schritt.
* Wird ein Eingang, ein Bauteil oder die Datei einer Schaltung umbenannt oder verschoben, ziehen die `.fsim` des Projekts nach: eine offene mit einem Undo-Schritt, die anderen beim Speichern der Schaltung.

**Gemessen** (Last in Prozent eines Kerns, der Rechner fünffach überbelegt; der Prüflauf fragt jede Millisekunde nach und braucht allein schon 17 %, nicht vergleichbar mit der Tabelle oben):

| | vorher | jetzt |
|---|---|---|
| ohne Seite | - | 17 bis 18 % |
| elf Objekte, die Schaltung läuft (`FrontPanel`) | so nicht gemessen | 26 % |
| die Ampel, nichts ändert sich | 36 % | 21 % |
| ... davon der Thread der Schaltung | 6,5 % | 0,6 % |
| die Ampel mit Programm, eine Lampe atmet, 30 Bilder je Sekunde | 35 % | 27 bis 29 % |
| Bilder je Sekunde, wenn nichts sich ändert | 28 | 1 |

Von der Hand am Taster bis zum Programm vergehen im Median 25 und 31 ms (zwei Läufe mit je 20 Drücken, der längste Weg 42 und 69 ms), bis die Antwort wieder in spark ist, 48 ms. Einzelne Drücke liegen auf dem überlasteten Rechner also über 40 ms. Der größte Teil ist ein Umlauf von spark.

Woher die Last kam, und was dagegen getan ist: Das Oszilloskop malte 30 mal je Sekunde dasselbe Bild; jetzt nur noch ein anderes. Jedes Bild ordnete das ganze Fenster neu an und malte ein Rechteck um alle Änderungen; `Element.Repaint` malt jede Stelle für sich und ordnet nichts an.
Der Kern rechnete jeden Zeitschritt; eine Schaltung in Ruhe rechnet er nicht mehr, ihre Zeit und ihre Aufzeichnung laufen weiter, und sein Thread wacht seltener auf.

**S5 ist gebaut** (28.12.2026): Ein natives Programm unter dem Debugger treibt und hört die Schaltungen wie eines in der VM, mit gcc und mit TinyCC. Es ist dieselbe Datei (`native/abi/fire_sim_link.h`), ein Teil des Agenten im Debug-Build; ein Release-Build enthält nichts davon.
Neu ist auch: Eine Seite, die erst während des Laufs geöffnet wird, macht mit; sie bekommt zuerst den Stand der Pins.

| | VM | nativ, gcc | nativ, TinyCC |
|---|---|---|---|
| von der Hand zum Programm: Median, längster Weg (je Lauf 20 Drücke) | 15 bis 19 ms, 38 ms (5 Läufe) | 12 ms, 29 ms (1 Lauf) | 17 bis 18 ms, 32 ms (3 Läufe) |
| 200 000 Wechsel eines Pins mit Leitung | 1,2 s | 2,6 s | - |
| ... ohne Leitung | 20 s (jeder Wechsel geht an das Devices-Panel) | 2,4 s | - |
| ... Release-Build | - | 0,6 s | - |

**S6 ist gebaut** (28.12.2026): alle Teile mit S6 in der Tabelle, als Elemente des Schaltplans und als Objekte ([Bild](../images/circuit-instruments-dark.png), [Oszilloskop](../images/circuit-scopes-light.png),
[Bedienung](../circuits/README.md#parts-as-they-look-uicircuitface)). Die Messwerte stimmen mit den gerechneten überein, in der VM und nativ; vier Ziffern im Wechsel zeigen jede ihre eigene. Abweichungen und Ergänzungen:

* Das Multimeter gibt es in einer Größe; der Zoom der Seite ändert sie. `Probe` behält seine kleine Digitalanzeige.
* Ω misst mit 1 mA aus höchstens 3 V bis 10 MΩ. Liegt eine fremde Spannung an, steht `Err` da, bei Überlauf `OL`.
* Das Netzteil hat eine einstellbare Strombegrenzung (28.12.2026, auf Wunsch des Besitzers): Der Drehknopf stellt mit dem Schalter V/A die Spannung oder die Grenze ein, der rechte Anschlag heißt ohne Grenze. *CV* und *CC* zeigen, was gerade gilt ([Bild](../images/circuit-supplies-light.png)). Im Schaltplan ist es `limit` an `Source` und `Rail`; Zeichnungen ohne die Angabe haben keine Grenze. Eine Gleichspannung mit Grenze nimmt keinen Strom zurück (28.12.2026, Entscheidung des Besitzers): Liegt außen eine höhere Spannung an, zeigt es diese und 0 A, und weder *CV* noch *CC* leuchtet. Sinus und die anderen Wechselquellen brauchen beide Richtungen, dort gilt die Grenze in beiden. Sein Knopf trennt es von der Schaltung.
* Ein Lautsprecher und ein Summer sind hörbar, wenn ein Tongerät da ist, und zeigen ihre Lautstärke auch ohne. Stumm geschaltet nehmen sie weiter ihren Strom auf.
* Was an einem Instrument eingestellt ist, bleibt wie die Stellung eines Schalters, bis im Schaltplan ein anderer Wert steht.
* Ein angehaltenes Oszilloskop rechnet Spektrum und XY aus dem, was die Schaltung zuletzt aufgezeichnet hat.
* Beim Import aus Falstads Simulator bleiben Anzeigen mit gemeinsamer Anode oder Kathode noch weg.

**S7 ist gebaut** (28.12.2026): I2C- und SPI-Teile an den Bussen des Programms, in der VM und nativ mit gcc und tcc ([Bild](../images/spark-simulation-buses-dark.png), [Bedienung](../tools/spark.md#the-pins-of-a-program)). Ein Poti kommt über den ADC ins Programm
und stellt über den DAC die Helligkeit einer LED; vier Schalter kommen über SPI herein und als Ziffer wieder heraus. Abweichungen und Ergänzungen:

* Verbunden werden Kanäle und Bits: `i2c:sim/0x60/Out0`, `i2c:sim/0x48/In0`, `spi:sim/Q0-7` (gesendet) und `spi:sim/D0-7` (Antwort). Bis zu vier Schieberegister hängen hintereinander, `Q0` bis `Q31` und `D0` bis `D31`.
* `I2cAdc`, `I2cDac`, `SpiShiftOut`, `SpiShiftIn` und `GpioLine` in der Zeichnung gehören von selbst dem Programm. In der Tabelle stehen sie als feste Zeilen, geändert werden sie im Schaltplan.
* Damit das Programm die Geräte schon in seiner ersten Zeile findet, wartet der erste Zugriff auf den Bus, bis spark alle Geräte genannt hat, höchstens 3 s. Ohne Geräte dauert das nur, bis das Dokument der Simulation offen ist.
* Die Antwort an SPI liest das Programm ohne Rückfrage: es bekommt die Pegel, die spark zuletzt gemeldet hat. Die Bitreihenfolge (`lsbFirst`) bleibt unbeachtet, wie bei den Teilen im Programm.
* Register anderer Chips (Sensoren mit eigenem Protokoll) legt weiter das Programm mit `I2c.Sim` an.

**S8, erster Teil, ist gebaut** (28.12.2026): Tastenfeld, Textanzeige, Motor/Lüfter und Servo mit Modell, Aussehen ([Bild](../images/circuit-devices-light.png)) und Symbol, in der VM und nativ. Ein Programm fragt das Tastenfeld ab und schreibt die Tasten auf die Anzeige am I2C-Bus
([Bild](../images/spark-simulation-terminal-dark.png)). Abweichungen und Ergänzungen:

* Die Textanzeige kennt alle Befehle des HD44780 mit 4 und 8 Leitungen, eigene Zeichen und das Verschieben. Über I2C sitzt sie hinter dem üblichen Portbaustein (PCF8574, 0x27). Es fehlen: Lesen und Busy-Flag (sie ist nie beschäftigt), der Kontrast-Anschluss, die japanischen Zeichen.
* An einzelnen Pins braucht das Programm die Wartezeiten aus dem Datenblatt, etwa 100 µs je Halbbyte. Schnellere Wechsel werden schon im Programm zusammengefasst, weil die Leitung sonst überläuft; über I2C geht nichts verloren.
* Eine Anzeige hat keine Register, deren letzter Stand genügt. Deshalb bleibt alles aufgehoben, was an sie geschrieben wurde, bis zu 4096 Meldungen je Adresse; ein Dokument, das später dazukommt, bekommt es nachgereicht.
* Ein Programm muss nach dem Umschalten einer Zeile etwa 50 ms warten, bis es die Spalten liest, weil die Antwort der Schaltung 20 bis 40 ms braucht (Abschnitt "Ablauf"). Die üblichen Bibliotheken warten nur Mikrosekunden und finden die Taste dann in einer falschen Zeile. Abhilfe ist der Gleichschritt (S9). Eine Schaltung im Programm selbst kennt die Verzögerung nicht.
* Drei Tasten an den Ecken eines Rechtecks verbinden auch die vierte, wie bei einem Tastenfeld ohne Dioden.
* Die Last eines Motors wächst mit der Drehzahl, wie bei Lüfter und Pumpe. Losgelassen und abgeschaltet läuft er als Generator aus.
* Die Stellung eines Tastenfelds bleibt nicht erhalten, wenn der Schaltplan geändert wird, so wie bei Tastern; die Last eines Motors bleibt.

**S8, zweiter Teil, ist gebaut** (28.12.2026): Grafikanzeige, Matrix 8 x 8, Schrittmotor, Drehgeber, DIP-Schalter, RGB-LED und LED-Balken mit Modell, Aussehen ([Bild](../images/circuit-screens-light.png)) und Symbol, in der VM und nativ. Ein Programm zeichnet auf die Anzeige am I2C-Bus und
die Matrix am SPI-Gerät ([Bild](../images/spark-simulation-pictures-light.png)) und liest Drehgeber und DIP-Schalter. Abweichungen und Ergänzungen:

* Am Bus gehört die Grafikanzeige (`pins` = i2c, 0x3C) und die Matrix (`pins` = spi) von selbst dem Programm, wie die Textanzeige. Die Grafikanzeige hat keinen Anschluss an das SPI-Gerät, weil ihre Leitung D/C dort fehlt; mit `4wire` hängt sie an einzelnen Pins.
* Die Grafikanzeige bleibt dunkel, bis das Programm die Ladungspumpe einschaltet (0x8D, 0x14), wie die üblichen Module; die Verbindung sagt das. Selbsttätiges Rollen fehlt, die Befehle werden angenommen.
* Wer später dazukommt, bekommt auch bei diesen Anzeigen alles nachgereicht. Gekürzt wird nur am Anfang einer Übertragung, bei Bildern um ganze Bilder.
* Der Schrittmotor folgt den Strömen der Wicklungen, auch in halben Schritten, und verliert Schritte, wenn er schneller getrieben wird, als er kann. Die Last an der Welle fehlt.
* Der Drehgeber wechselt alle 5 ms einen Kontakt, 20 ms je Rastung. spark meldet Wechsel in Bündeln, einmal je Bild. Damit ein Programm, das die Leitungen immer wieder liest, jeden Wechsel sieht, behalten schnelle Wechsel im Programm ihren Abstand; ein Wechsel wartet höchstens 100 ms.
  Ein Programm, das nur selten liest, sieht wie auf einem Board nur den letzten Stand.

**S9 ist gebaut** (28.12.2026): der Gleichschritt, in der VM und nativ mit gcc und tcc. Ein Knopf in der Leiste der Simulation schaltet ihn ein ([Bild](../images/spark-simulation-lockstep-light.png)); ausgeschaltet fragt und wartet das Programm nirgends.

* **Ablauf:** Liest das Programm einen verbundenen Eingang, schickt es eine Frage mit seiner Zeit und wartet. spark rechnet die Schaltungen bis dorthin, schickt die geänderten Pegel und dann die Antwort ([VM_C](VM_C.md#leitung-zur-simulation)). Dasselbe gilt für Flanken
  (`PollEdge`, `WaitEdge`), Wandler der Schaltungen am I2C-Bus und die Antwort an SPI. Ausgänge und Register anderer Geräte warten nie.
* **Kein eigener Thread** in spark: solange das Programm in kurzen Abständen fragt, antwortet spark in einem Zyklus bis zu 12 ms lang weiter. Ein Lesen dauert dann meist etwa 0,1 bis 0,3 ms, zwischen zwei Zyklen so lange wie ein Bild der Oberfläche.
* **Es hängt nie:** Die Frage wartet höchstens 250 ms. Danach läuft das Programm ohne Warten weiter, bis die Antwort doch kommt, und die Tabelle sagt es zwei Sekunden lang. Ausschalten, Pause der Simulation, Schließen des Tabs, Haltepunkt und das Ende von spark beenden das Warten sofort.
* **Gemessen:** Ein Tastenfeld, das mit 10 µs zwischen Zeile und Spalten abgefragt wird, findet jede Taste; ein Durchgang mit 5 ms Pause dauert etwa 10 bis 13 statt 6 ms. Bei 10 kΩ und 1 µF wechselt der Eingang auf zwei Zeitschritte genau (7,99 ms). Die gemessene Zeit
  ist trotzdem nur so fein, wie das Programm liest: die Uhr des Programms läuft beim Warten weiter. Fällt der Wechsel zwischen zwei Zyklen von spark, misst es einige Millisekunden zu viel.
* Er gilt, sobald die Simulation das Programm kennt, einige Hundertstelsekunden nach dem Start. Die Einstellung gehört zur Erweiterung wie "Bei Haltepunkt weiterlaufen", nicht zur Datei `.fsim`.

Mit **S1 bis S5** ist der Wunsch für Programme in der VM und für native erfüllt. Die Build-Action `automation` ([AUTOMATION](AUTOMATION.md)) hält Aufbau und Schaltungen in `automation/` aus dem Programm heraus.

**Später QEMU.** Aufbau, Verbindungen und Objekte bleiben, neu ist die Quelle der Ereignisse: ein GPIO-, I2C- und SPI-Modell in einem lokalen QEMU spricht über ein `chardev` dieselbe Leitung statt des Chips `sim`; das Gerät heißt dann `gpio:qemu`. Die Uhr ist die
virtuelle Zeit von QEMU (`-icount`), die bei einem Halt im GDB-Stub von selbst steht; das macht auch den Gleichschritt einfach. PWM kommt dort als Flanken und muss gemessen werden. Echte Boards bleiben außen vor.

## 9. Festgelegt

Der Besitzer hat den Entwurf mit seinen Empfehlungen angenommen (27.12.2026):

1. Die Schaltung hält mit dem Programm an; "weiterlaufen" ist wählbar.
2. Der Aufbau ist eine eigene Datei `.fsim` in `automation/`.
3. Für eine LED oder einen Taster direkt am Pin pflegt spark selbst ein kleines Biscuit in `automation/`; es berücksichtigt die Pulls.
4. 20 bis 40 ms Verzögerung für Eingänge genügen; der Gleichschritt (S9) kommt nur bei Bedarf. Dazu der Besitzer (28.12.2026): "Der Gleichschritt sollte hochstens über einen extra Button oder menüeintrag aktivierbar sein."
5. Verbunden und gezeigt wird nur beim Debuggen.
6. Zuerst kommen Tastenfeld, Textanzeige, Motor und Servo (S8).
