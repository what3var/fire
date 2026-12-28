# Grafik – Framebuffer, Zeichnen und Fenster

Die Grafikschicht von fire: `#import "graphics"` und `#import "windows"`. Sie ist **eine C-Bibliothek** für die VM und den nativen Build: die VM lädt sie als
Bibliothek der Pakete (`libfire_gfx`), der native Build übersetzt sie mit. Benutzen: [Graphics](../graphics/README.md), [Windows](../ui/windows.md); die Anzeigen je Betriebssystem
und die Beschleunigung: [UI_PLATFORM](UI_PLATFORM.md).

## Aufteilung

| Paket | C-Dateien | Inhalt |
|---|---|---|
| `graphics` | `fire_gfx.h` | Farben, Palette, `Framebuffer`, Oberfläche mit Blending, `Brush`, `Pen`, Formen, `Renderer`, Blit |
| | `fire_gfx_images.h` | PNG, BMP, GIF lesen, PNG schreiben |
| | `fire_gfx_text.h`, `fire_gfx_font.h`, `fire_gfx_ttf.h`, `fire_gfx_cff.h`, `fire_gfx_otl.h`, `fire_gfx_hint.h` | Schriften: Bitmap, TrueType, OpenType |
| | `fire_gfx_fx.h`, `fire_gfx_gpu.h` | Rundungen, Schatten, Blur, Materialien; die Beschleunigung mit Vulkan |
| | `fire_gfx_slicer.h` | Bild -> Werkzeugbahnen |
| | `fire_bridge_graphics.h` | die nativen Funktionen des Pakets |
| `windows` | `fire_bridge_windows.h` | Fenster, Ereignisse, Fenster-Manager |
| | `fire_display_*.h` | die Anzeigen (Win32, X11, Wayland, Cocoa, Web, headless, DOS, none) |

**Warum diese Trennung**: die Grafik selbst enthält keine Fenster-Abhängigkeit. Ein Programm, das nur `graphics` importiert, läuft auch dort, wo es kein Fenster gibt (ein
Display auf einem Board, eine Datei als Ausgabe). `#import "windows"` schaltet `graphics` mit zu, `#import "ui"` beide.

## Die Brücke zur Skriptsprache

Die nativen Funktionen tragen je Art ein Präfix (`__GRPHFb...`, `__GRPHRnd...`, `__GRPHBsh...`, `__GRPHPen...`, `__GRPHTxt...`, `__GRPHWin...`); aufgezählt sind sie in
`graphics.fireproj` und `windows.fireproj`. Die Klassen in `graphics.fire` und `windows.fire` verstecken sie: ein Objekt holt sich im Konstruktor eine ID, reicht sie bei jeder
Methode weiter und gibt sie in `destruct()` frei. Ein Programm sieht nie eine rohe ID.

Alle Arten sind **unabhängig**: ein `Renderer` ist an einen Framebuffer gebunden, ein Fenster zeigt einen Framebuffer an, aber keines besitzt das andere. Ein Framebuffer geht
darum auch ohne Fenster. Die IDs der Framebuffer und Renderer werden nie wiederverwendet: eine zu spät weitergereichte zeigt ins Leere, nicht auf ein neues Objekt. Die der Pinsel
und Stifte haben eine Generation und werden wieder benutzt (die Oberfläche legt sehr viele an).

Schlägt die Erzeugung fehl, wirft der Konstruktor eine `HandleUnavailableException`. Eine native Bild-Funktion, die scheitert, liefert -1, der Grund steht in `__GRPHFbLastError()`, und
die Klasse macht daraus die Ausnahme.

### Zeichnen mit Pixel-Koordinaten, Text, Mausposition, Ereignis-Warteschlange

- **Farben als Zahl:** ein `int[32]`, in jedem Programm gleich breit. **0 bis 255 ist ein Palette-Index, jede andere Zahl ein direkter Wert** (`r + g*256 + b*65536 + a*16777216`, Alpha 255 = deckend) - siehe
  "Farbmodi und Farbangaben". `GetPixel` liefert die Farbe als 32-Bit-Zahl MIT Vorzeichen (deckende Farben also negativ).
- **Mausposition in Framebuffer-Pixeln:** das Fenstersystem meldet Fenster-Koordinaten, das Fenster darf aber skaliert werden (der Framebuffer wird gestreckt); die Anzeige rechnet Position und
  Bewegung auf Framebuffer-Pixel um. Texteingabe ist eingeschaltet.
- **Ereignisse abfragen statt Callback:** neben den Callbacks (`Register...`, sie laufen auf dem Programm-Thread, während `Tick` die Ereignisse holt) gibt es `Window.EnableEvents()` und
  `Window.NextEvent()`: die Ereignisse landen in einer Warteschlange (höchstens 4096), und das Programm holt sie ab. Ein Ereignis ist ein Array: `[0]` der
  Typ (`EventType`), der Rest je Typ - `MouseDown`/`MouseUp` `[typ, taste, x, y]`, `MouseMove` `[typ, x, y, tasten]`, `MouseScroll` `[typ, scrollX, scrollY, x, y]`, `KeyDown`/`KeyUp`
  `[typ, keycode, scancode, modifier, wiederholt]`, `TextInput` `[typ, text]`, `Close` `[typ]`; Positionen sind ganze Pixel.
- Die Oberflächen-Bibliothek `#import "ui"` baut darauf auf, siehe [User interfaces](../ui/README.md).

## Palette

Ein Framebuffer hat eine **Palette** aus 256 Farben, jeder Eintrag ist änderbar (wie ein VGA-Palettenregister: der Index bleibt, die Farbe dahinter ändert sich). Die Vorgabe folgt
xterm-256: 0-15 die klassischen 16 CGA/QBasic-Farben, 16-231 ein 6x6x6-Farbwürfel, 232-255 ein 24-stufiger Graukeil. Mehrere Renderer auf demselben Framebuffer teilen sie; bei einem
Palette-Framebuffer IST sie die Farbtabelle des Bildes.

## Farbmodi und Farbangaben (`ColorMode`, `Paint`, `Pixel`)

Ein Framebuffer hat einen **Farbmodus** (`new Framebuffer(w, h, ColorMode.Rgba)` oder `ColorMode.Palette`):

**Enum und int.** Ein Enum ist für die Überladung ein eigener Typ ([SPEC](SPEC.md) 5.4.3): jede Methode und jeder Konstruktor, der einen `ColorMode`, `BlitMode`,
`PenShape`, `PathKind` oder `FillStrategy` nimmt, hat eine Überladung desselben Namens mit dem Enum und eine mit der Zahl (Modus 0 `Rgba`, 1 `Palette`, beim Laden -1 wie die Datei; Blit 0 `Copy`,
1 `Transparent`, 2 `Blend`; Stift 0 `Round`, 1 `Square`; Bahn 0 `Fill`, 1 `Outline`; Strategie 0 `Contour`, 1 `ZigZag`, 2 `OutlineOnly`): `new Framebuffer`, `FromImage`/`FromResource`/`FromFile`/`FromPixels`,
`Blit`/`BlitRegion`/`BlitScaled`, `new Pen`, `new ToolPath`, `new Slicer` (das Feld `Slicer.Strategy` ist eine `FillStrategy`, der int-Konstruktor wandelt die Zahl um: `1!FillStrategy`). Die Enum-Form ruft die int-Form auf; das Ergebnis ist dasselbe.

- **`Rgba`** (Vorgabe): 4 Byte je Pixel (R, G, B, A), jede Farbe direkt.
- **`Palette`**: 1 Byte je Pixel, ein Index in die 256-Farben-`Palette` des Framebuffers (wie VGA-Modus 13h). Wer einen Palette-Eintrag ändert, ändert die Farbe ALLER Pixel mit diesem Index
  (Paletten-Animation). Das sichtbare Abbild (RGBA) wird erst bei Bedarf aus den Indizes und der Palette berechnet (`fire_gfx_fbResolve`, vor dem Anzeigen, nur wenn sich etwas geändert hat). `Framebuffer.TransparentIndex` merkt den durchsichtigen Index eines geladenen Bildes.

**Speicherlayout und Palette-Index.** Ein Pixel ist ein 32-Bit-Wort `r + g*256 + b*65536 + a*16777216`, im Speicher die Bytes R, G, B, A. Ein Palette-Index (0-255) belegt dabei nur das unterste Byte, also den **R-Kanal**; G, B und **Alpha bleiben 0** - der Index überschreibt den Alpha-Kanal nie, ein Wechsel des Kanals oder des Formats ist nicht nötig. Die einzige Kollision sind durchsichtige Farben mit G = B = 0 (vor allem `0` = durchsichtiges Schwarz, das als QBasic-Schwarz, Index 0, gelesen würde). Darum ist die **kanonische durchsichtige Farbe `(0, 1, 0, 0)` = 256** (`UI.Color.Transparent()`): komplett durchsichtig, aber kein Index. `GetPixel` gibt ein Pixel, das als Index gelesen würde (also immer ein durchsichtiges), als 256 zurück - so bleibt ein gelesenes und wieder geschriebenes Pixel durchsichtig.

Welche Farbe ein Aufruf meint, sagt die **Farbangabe**: **eine Zahl von 0 bis 255 ist ein Palette-Index, jede andere ein direkter RGBA-Wert**. Der Framebuffer löst sie für sich auf: in einem RGBA-Framebuffer wird ein Index über die Palette zur Farbe, in einem Palette-Framebuffer ein direkter Wert auf den nächsten Eintrag der Palette abgebildet (kleinster Abstand in R, G, B; Alpha zählt nicht). So zeichnet jeder Aufruf in jedem Modus, und ein RGBA-Framebuffer kann nach Belieben mit Palette-Indizes arbeiten ("hybrid"). Ein Palette-Index bleibt bis zum Zeichnen ein Index: `Renderer.SetColor(14, 1)`
färbt NEU gezeichneten Text um, wenn man die Palette danach ändert. Bereits gezeichnete Pixel eines RGBA-Framebuffers ändern sich nicht (sie speichern Farben), die eines Palette-Framebuffers schon.

**Palette aus fire** (`Framebuffer`): `GetPaletteColor(i)` (vorzeichenlose Zahl), `SetPaletteColor(i, farbe)`, `SetPaletteRgb(i, r, g, b)`, `ReadPalette(mitAlpha = false)` / `WritePalette(puffer)` als Puffer (768 Byte R,G,B oder 1024 Byte R,G,B,A), `TransparentIndex`.
Ein falscher Index oder eine falsche Pufferlänge ist eine `GraphicsException`.

## Renderer, Brush, Pen, Alpha-Blending

Der **Renderer** zeichnet auf einen Framebuffer. Er hat einen Cursor, Textfarben und Zellen (`Print`, `Locate`) und nimmt für alles andere Pinsel und Stifte statt Farben. Beide
tragen eine Farbe nach dem Schema oben.

- **`Brush`** (abstrakt; `SolidBrush(farbe)`): alle Füllungen und die Flächenfüllung - `FillRect`, `FillCircle`, `FillEllipse`, `FillTriangle`, `FillPolygon`, `FloodFill`, `FloodFillBorder`. Am Renderer: `r.FillRect(x, y, w, h, pinsel)`, `r.Fill(pinsel)` (ganzer Schirm),
  `r.FillCircle(cx, cy, rad, pinsel)`, `r.FillEllipse(cx, cy, rx, ry, pinsel)`, `r.FillTriangle(x0, y0, x1, y1, x2, y2, pinsel)`, `r.FillPolygon(punkte, pinsel)`, `r.FloodFill(x, y, pinsel)`, `r.FloodFillBorder(x, y, pinsel, randFarbe)`.
  Die Fläche eines Flood-Fills wird zuerst festgestellt und dann gefüllt (eine halbdurchsichtige Füllung ändert die Fläche also nicht mitten im Füllen).
- **`Pen(farbe, breite = 1, form = PenShape.Round)`**: Punkt, Linie oder Pfad - `DrawPoint(x, y, stift)`, `DrawLine(x0, y0, x1, y1, stift)`, `DrawPath(punkte, stift, geschlossen = false)`; dazu die Umrisse `DrawRect`, `DrawCircle`, `DrawEllipse`, `DrawTriangle`,
  `DrawPolygon` (sie sind Pfade). Breite 1..512; `PenShape.Round` (Kreisspitze: Pixel mit `(2i-(w-1))^2 + (2j-(w-1))^2 <= w^2-1`) oder `PenShape.Square`. Die Spitze wird **vorgerendert** (die Zeilen des Stempels) und dann nur noch kopiert bzw. gemischt;
  ein halbdurchsichtiger Stift mischt die VEREINIGUNG aller Stempel genau einmal (Überlappungen werden nicht doppelt gemischt).
- Eigenschaften: `SolidBrush.Color`, `Pen.Color/Width/Shape` (änderbar; ein Stift rendert dann neu).
- Text: `DrawText(x, y, text, vordergrundPinsel, hintergrundPinsel = undefined)`; ohne Hintergrundpinsel bleibt die Zelle unberührt. Mit `font` und `size` als weiteren Argumenten (`DrawText(x, y, text, pinsel, hintergrund, Fonts.Get("Name"), 18)`) wird eine andere Schrift benutzt - eine der eingebauten Bitmap-Schriften (`"8x8"`, `"8x14"`, `"8x16"`; 686 Zeichen für Latein, Griechisch, Kyrillisch und Zeichen, auf kleinen Boards und 16-Bit-Zielen die 256 von CP437) oder eine TrueType-Schrift (eingebettet oder auf dem System); siehe [Fonts: bitmap and TrueType text](../graphics/fonts.md). `SetPixel`/`GetPixel`/`GetPixelIndex` und `Clear`/`ClearTo(farbe)` bleiben farbbasiert.

**Alpha-Blending** ist schaltbar (`renderer.AlphaBlending`, Vorgabe an):

- Gemischt wird nur in einem **32-Bit-(RGBA-)Puffer** und nur bei an. Ein deckendes Pixel (Alpha 255) wird kopiert, ein durchsichtiges (0) lässt das Ziel unverändert, dazwischen wird nach Alpha gemischt (`fire_gfx_mix`).
- In einem **Palette-Puffer** gibt es kein Blending: Alpha >= 128 = Kopie, sonst bleibt das Ziel unverändert.
- Aus: jedes Pixel wird kopiert (alle Pixel ohne Alpha-Prüfung; `BlitMode.Blend` verhält sich wie `Transparent`).
- `Clear`, `ClearTo(farbe)` und das Scrollen setzen Pixel immer roh (ohne Blending).

**Beschneidungsrechteck:** `renderer.SetClip(x, y, w, h)` beschränkt alle Zeichenfunktionen (Füllungen, Formen, Text, `Print`, `Blit...`) auf das Rechteck (geschnitten mit dem Framebuffer); `renderer.ResetClip()` hebt es auf. `Clear`, `ClearTo(farbe)` und das Scrollen des Terminals gelten immer für den ganzen Framebuffer. Die UI-Bibliothek
nutzt es für Bildlauf-Ausschnitte und Listen (`Root.PushClip/PopClip`).

In C: `FireGfxSurface`, `FireGfxBrush`, `FireGfxPen`, `FireGfxRenderer` (`fire_gfx.h`). Der Software-Renderer ist die Referenz; `Framebuffer.Accelerated` zeichnet mit Vulkan
([UI_PLATFORM](UI_PLATFORM.md#beschleunigung-mit-vulkan)).

## Mehr Zeichenfunktionen

Alle in Pixel-Koordinaten, am Rand still beschnitten, in beiden Farbmodi mit denselben Pixeln (ganzzahlig, ohne Fließkomma; sie schreiben in eine Senke - Pinsel füllen Zeilen, Stifte stempeln). Füllungen gehören dem `Brush`, Umrisse dem `Pen` (siehe oben):

- **Kreis, Ellipse:** `DrawCircle(cx, cy, r, stift)`, `FillCircle(cx, cy, r, pinsel)`, `DrawEllipse(cx, cy, rx, ry, stift)`, `FillEllipse`. Die Fläche ist die Menge der Pixel um die Mitte mit `(2dx)^2/(2rx+1)^2 + (2dy)^2/(2ry+1)^2 <= 1` (beim Kreis `dx^2 + dy^2 <= r^2 + r`);
  Linie und Füllung kommen aus denselben Zeilen, die Linie ist also lückenlos und liegt genau auf dem Rand der Fläche. Radius 0 = ein Pixel; ein negativer Radius zeichnet nichts; Radien über 16384 werden begrenzt.
- **Dreieck, Polygon:** `DrawTriangle`/`FillTriangle` (sechs Koordinaten), `DrawPolygon(punkte, stift, geschlossen = true)` / `FillPolygon(punkte, pinsel)` mit `punkte` = Array `[x0, y0, x1, y1, ...]`. Gefüllt wird nach der Even-Odd-Regel (ein Pentagramm
  hat ein leeres Zentrum), die Randpixel gehören zur Fläche. Zu wenige Punkte zeichnen höchstens einen Strich, nie eine Ausnahme.
- **Fläche füllen:** `FloodFill(x, y, pinsel)` füllt die 4er-zusammenhängende Fläche, die die Farbe (den Index) des Startpixels hat; `FloodFillBorder(x, y, pinsel, rand)` füllt bis zu Pixeln der Farbe `rand` (wie `PAINT` in QBasic). Zeilenweise mit eigenem Stapel, also
  auch für ganze Bildschirme ohne Rekursionstiefe.
- **Kopieren (`Blit`):** `Blit(quelle, x, y, modus = 0, schluessel = -1)` kopiert einen anderen Framebuffer (z.B. ein geladenes Bild), `BlitRegion(quelle, sx, sy, sw, sh, dx, dy, ...)` einen Ausschnitt, `BlitScaled(quelle, sx, sy, sw, sh, dx, dy, dw, dh, ...)` skaliert auf
  `dw x dh` (nächster Nachbar; eine NEGATIVE Breite/Höhe spiegelt). `BlitMode`: `Copy` (alles), `Transparent` (durchsichtige Quellpixel bleiben aus: RGBA-Quelle Alpha 0, Palette-Quelle der Farbschlüssel `schluessel` bzw. der `TransparentIndex` des Bildes),
  `Blend` (halbdurchsichtige RGBA-Pixel werden nach Alpha mit dem Ziel gemischt - nur bei eingeschaltetem `AlphaBlending` und RGBA-Ziel; in einem Palette-Ziel zählt Alpha ab 128 als deckend). Über die Farbmodi hinweg: Palette -> RGBA über die Palette der Quelle; RGBA -> Palette auf den nächsten Eintrag der Ziel-Palette;
  Palette -> Palette direkt, wenn beide Paletten gleich sind, sonst über den nächsten Eintrag (wer ein Bild mit seiner eigenen Palette auf den Schirm bringen will, übernimmt vorher dessen Palette: `schirm.WritePalette(bild.ReadPalette(true))`). Derselbe Framebuffer als Quelle und Ziel ist erlaubt.
- `GetPixelIndex(x, y)`: der Palette-Index des Pixels (RGBA: der nächste Eintrag).

## Bilder laden

Der Decoder (`fire_gfx_images.h`, keine Fremdbibliothek) erkennt **PNG, BMP und GIF** an den ersten Bytes (nicht an der Endung) und liefert entweder **indiziert** (Indizes + Palette bis 256 Farben + `TransparentIndex`) oder **Truecolor** (RGBA je Pixel).
- **PNG:** alle Farbarten (Grau, RGB, Palette, Grau+Alpha, RGBA) in 1, 2, 4, 8 und 16 Bit, Adam7-Verschränkung, `tRNS` (Palette, Grau-/RGB-Schlüssel), Prüfsummen. 16 Bit wird auf 8 Bit gekürzt. Palette-Bilder bleiben indiziert, Grau und alles andere wird Truecolor.
- **BMP:** 1, 4, 8 Bit mit Palette (auch RLE4/RLE8) -> indiziert; 16, 24, 32 Bit (auch mit Bitmasken, 32 Bit mit unbenutztem Alpha-Byte = deckend) -> Truecolor; von oben oder unten; OS/2-Kopfzeile.
- **GIF:** das ERSTE Bild (eine Animation liefert ihr erstes Einzelbild), LZW, verschränkt, Transparenz; immer indiziert. Größe des logischen Bildschirms.
- Fehler (unbekannt, abgeschnitten, Prüfsumme, absurde Größe über 64 Millionen Pixel, nicht unterstützte Variante) sind in fire eine `ImageException`; eine beschädigte Datei darf nie etwas anderes auslösen.

Aus fire (`#import "graphics"`):
- `Framebuffer.FromFile(pfad, modus = -1)` und `Framebuffer.FromImage(puffer, modus = -1)` (ein `byte`-Puffer mit den Bytes einer Bilddatei, z.B. aus `IO.File.ReadAllBytes` oder einem Stream) legen einen NEUEN Framebuffer in der Größe des Bildes an. `modus -1`: wie das Bild -
  indiziert (PNG mit Palette, GIF, BMP bis 8 Bit) wird ein **Palette-Framebuffer mit der Palette der Datei**, alles andere **RGBA**. `ColorMode.Rgba`/`ColorMode.Palette` erzwingt einen Modus: ein indiziertes Bild in einen RGBA-Framebuffer wird über seine Palette aufgelöst, ein Truecolor-Bild in einen
  Palette-Framebuffer je Pixel auf den nächsten Eintrag der Standard-Palette abgebildet (ohne eigene Palette zu berechnen, Alpha geht dabei verloren).
- `FromFile` liest nur, was der Host zum Lesen erlaubt (`FIRE_IO_POLICY`, die Sandbox: [SANDBOX](SANDBOX.md)), wie `IO.File`. `#import "filesystem"` braucht es dafür nicht.
- `framebuffer.ToPng()`: der Framebuffer als Bytes einer PNG-Datei (RGBA, 8 Bit je Kanal; ein Palette-Framebuffer über seine Palette, sein durchsichtiger Index wird durchsichtig) - zum Speichern
  (`IO.File.WriteAllBytes`) oder für die Zwischenablage; `Framebuffer.FromImage` liest es zurück. In C: `fire_gfx_encodePng` (Deflate mit den festen Huffman-Codes und LZ77).
- `Framebuffer.FromPixels(breite, hoehe, puffer, modus = 0, palette = undefined)`: ein Framebuffer aus rohen Pixeln, zeilenweise von oben nach unten - `Rgba` `breite*hoehe*4` Byte (R, G, B, A je Pixel), `Palette` `breite*hoehe` Byte (je Pixel ein Index) und optional eine Palette (768 oder 1024 Byte).
  `ReadBytes()`/`WriteBytes(puffer)` lesen und schreiben den ganzen Inhalt im selben Format (siehe "Byteweiser Framebuffer-Zugriff").
- Fehler sind `ImageException` (eine `GraphicsException`): unbekanntes Format, beschädigt, Datei nicht lesbar oder nicht erlaubt, falsche Pufferlänge.

## Slicer: Bild -> Maske -> Werkzeugbahnen

Zerlegt ein Bild in Linien fester Stärke (Fräs-/Plotterbahnen). `fire_gfx_slicer.h` arbeitet auf einer Maske: Euklidische Distanztransformation (Felzenszwalb/Huttenlocher), die Werkzeugmitte darf nur dort liegen, wo der Abstand zum Rand
mindestens der Linienradius ist; die Isolinie auf diesem Niveau ist die Randkontur (subpixelgenau per Marching Squares, Douglas-Peucker-Reduktion), das Innere wird mit Bahnen im Abstand `StepOver = Linienstärke * (1 - Overlap)` gefüllt. Alle Koordinaten sind Millimeter und beschreiben die Werkzeugmitte.

Aus fire (`#import "graphics"`):

```
var bild = Framebuffer.FromFile("logo.png")
var maske = bild.ToMask()                    // NEUER Palette-Framebuffer: Index 1 (weiß) = ausfräsen, Index 0 (schwarz) = nicht
var slicer = new Slicer(3.0, 0.1)            // 3-mm-Fräser, 0,1 mm je Pixel
var zickzack = new Slicer(3.0, 0.1, FillStrategy.ZigZag)   // Contour (Vorgabe) | ZigZag | OutlineOnly (slicer.Strategy ist die FillStrategy; new Slicer nimmt sie auch als Zahl 0, 1, 2)
var bahnen = slicer.Slice(maske)             // eine List<ToolPath>
foreach (b in bahnen) { print(b.Kind + " " + b.Closed + " " + b.Count()) ; print(b.X(0) + "," + b.Y(0)) }
```

- `Framebuffer.ToMask(threshold = 128, darkIsRemoved = true, alphaThreshold = 128)`: Pixel mit geringerer Deckkraft als `alphaThreshold` zählen nie; sonst entscheidet die Helligkeit `0,299 R + 0,587 G + 0,114 B` gegen `threshold` (dunkle Pixel werden ausgefräst, mit `darkIsRemoved = false` die hellen). Bei einem Palette-Bild wird jeder Palette-Eintrag nur einmal bewertet.
  Die Maske ist ein gewöhnlicher Framebuffer (auch mit `Blit`/`GetPixelIndex` benutzbar, Index 0 ist ihr `TransparentIndex`).
- `Slicer(linienstaerke, pixelgroesse)` mit den Feldern `Strategy` (eine `FillStrategy`, Vorgabe `Contour`), `FlipY` (Vorgabe true: Y nach oben wie bei Maschinenkoordinaten, von der Bildhöhe gezählt) und der Eigenschaft `StepOver`. Benachbarte Bahnen überlappen um die halbe Linienstärke (so bleiben bei `Contour` keine Restinseln), Punkte werden auf 1/4 Pixel genau reduziert.
  `Slice(maske)` nimmt jeden Framebuffer als Maske (Palette: Index ungleich 0; RGBA: sichtbar und nicht schwarz) und liefert eine `List<ToolPath>` - leer, wenn keine Stelle breit genug für die Linienstärke ist. Bei `Contour` kommen die Innenringe von innen nach außen, bei `ZigZag` waagerechte Zweipunktbahnen (abwechselnd links/rechts), zuletzt immer die Randkontur als Schlichtbahn.
- `ToolPath`: `Kind` (`PathKind.Fill`/`PathKind.Outline`), `Closed`, `Count()` (die Zahl der Punkte), `X(i)`, `Y(i)`.
- Eine Linienstärke oder Pixelgröße <= 0 ist eine `GraphicsException`.
- Geladen wird mit `Framebuffer.FromFile`/`FromImage` (PNG, BMP, GIF), die Maske kommt aus `ToMask`.

## Byteweiser Framebuffer-Zugriff

- Im **Palette-Modus** ist ein Byte ein Pixel: der Palette-Index (Offset = `y * Breite + x`), `ReadBytes`/`WriteBytes` haben `Breite * Hoehe` Byte.
- Im **RGBA-Modus** ist Byte-Offset 0 = R des ersten Pixels, 1 = G, 2 = B, 3 = A, 4 = R des zweiten Pixels, usw. - unabhängig von der Byte-Reihenfolge der Maschine.
- `ReadByte(offset)` / `WriteByte(offset, wert)` für ein Byte, `ReadBytes()` / `WriteBytes(puffer)` für den ganzen Inhalt.

## Kernideen

- **Ein Framebuffer ist die einzige Wahrheit.** `Renderer` schreibt nur in einen `Framebuffer`, nie direkt ins Fenster; die Anzeige liest den fertigen Inhalt nur aus. (Mit
  `Accelerated` liegt der Inhalt auf der GPU und kommt zurück, sobald jemand Pixel liest.)
- **Terminal-Emulation ist QBasic-artig.** `Print`, `SetColor`, `Locate` verändern Text, Farben und Cursor. Jedes geschriebene Zeichen übermalt die **gesamte Zelle** (außer der
  Hintergrund ist durchsichtig).
- **Kein Scrollback.** Erreicht der Cursor das Bildschirmende, rückt der Inhalt eine Zeile nach oben; was oben herausfällt, ist verloren.
- **Fenstergröße ist unabhängig vom Zeichenraster.** Die Anzeige streckt den Framebuffer auf das Fenster, solange `AutoResize` nichts anderes sagt (unten).

## Fenster-Manager (`WindowManager`, fire)

Im Skript (`#import "windows"`) taktet ein **`WindowManager`** die Fenster, die an ihm hängen: jedes holt seine Ereignisse (Callbacks, Warteschlange), ruft sein `OnCycle`
(ein `UI.Root` zeichnet dort) und zeigt sein Bild.

| | |
|---|---|
| `new Window(fb, "Titel", manager)` | das Fenster hängt sich gleich an `manager` (der Parameter ist optional); `window.Manager` ist sein Manager |
| `window.Show(modal = false)` | zeigt das Fenster auf seinem Manager (dem aus dem Konstruktor, sonst `WindowManager.Default`). Läuft der Manager noch nicht, wird er **gestartet**: ein eigener Thread öffnet die Fenster, holt ihre Ereignisse und zeigt ihre Bilder (etwa 60-mal je Sekunde). Das Programm läuft weiter. Läuft der Manager schon (sein Thread, ein `Run`, ein Ereignis eines seiner Fenster), wird nur angezeigt |
| `window.Show(true)` | **modal**: wie oben, aber der Aufruf kehrt erst zurück, wenn das Fenster geschlossen ist; solange bekommen die anderen Fenster des Managers keine Eingaben (sie werden weiter gezeigt, `window.IsBlocked`). Die Zyklen laufen auf dem aufrufenden Thread - auch wenn `Show(true)` aus einem Ereignis eines anderen Fensters kommt. Fenster, die währenddessen aufgehen, arbeiten normal; modale Fenster können verschachtelt werden |
| `window.Run()` | der Startpunkt eines Fensterprogramms (wie die Nachrichtenschleife eines STA-Threads): zeigt das Fenster wie `Show` und lässt den Manager - wenn ihn noch niemand betreibt - **blockierend auf dem aufrufenden Thread** laufen, bis alle seine Fenster geschlossen sind. Ein zweiter Aufruf startet keinen eigenen Loop: läuft der Manager schon, wird das Fenster dort nur gezeigt (aus einem Ereignis kehrt `Run` sofort zurück); läuft auf diesem Thread schon der Loop eines anderen Managers, bekommt dieser Manager einen eigenen Thread. Gestartet wartet `Run`, bis seine Fenster zu sind |
| `window.AutoClose` | `true` (Vorgabe): fordert der Nutzer das Schließen an (Knopf im Rahmen, Alt+F4), geht das Fenster zu - `Tick`/`Cycle` sagen `false`, ein `Run` oder `Show(true)` endet; Handler von `RegisterCloseRequest` hören es trotzdem. `false`: die Anfrage wird nur gemeldet (`EventType.CloseRequest`), das Programm entscheidet (etwa „Speichern?“) und schließt selbst mit `Close()` |
| `window.Close()` | schließt das Fenster (der nächste Zyklus nimmt es heraus, ein wartendes `Show(true)` kehrt zurück); `window.IsClosed` |
| `window.Tick()` | ein Zyklus nur dieses Fensters (ohne Manager) |
| `WindowManager.Default` | der Manager der Fenster, die keinen anderen haben; ein Programm kann weitere anlegen (`new WindowManager()`) |
| `manager.Attach(window)`, `manager.Detach(window)` | hängt an (von einem anderen Manager weg) bzw. nimmt heraus; nur das erste Fenster eines Managers wartet auf den Bildaufbau (VSync) |
| `manager.Start()` | startet den Thread (einmal); `false`, wo die Plattform keine Threads hat (WebAssembly, Geräte ohne Threads) - dort `Run`/`Tick` nehmen. Unter macOS gibt der Thread nur den Takt vor (unten) |
| `manager.Run()`, `manager.Tick()` | alle Fenster bis zum Schließen bzw. ein Zyklus aller Fenster auf dem aufrufenden Thread (die Regeln von `window.Run()`); `Run` auf einem gestarteten Manager wartet, bis seine Fenster zu sind |
| `manager.IsStarted`, `manager.IsRunning`, `manager.Count` | läuft der Thread? betreibt jemand die Fenster (Thread, `Run`, ein modales Fenster)? wie viele Fenster sind noch offen? |

**Was auf welchem Thread läuft.** Der Thread des Managers besitzt nur die Fenster des Betriebssystems (ein Fenstersystem bedient ein Fenster nur auf dem Thread, der es erzeugt hat - daher
öffnet sich ein Fenster erst, wenn der Thread, der es zeigt, es zum ersten Mal pumpt). Alles, was das Programm berührt - Callbacks, `NextEvent`, `OnCycle`, das Zeichnen -
läuft weiter auf dem Programm-Thread: der Thread des Managers bittet das Hauptprogramm nach jedem Zyklus um einen Lauf von `manager.Tick()`, das Hauptprogramm macht ihn an
seinem nächsten sicheren Punkt (wie Host-Callbacks: nach einem nativen Aufruf, in Schleifen, in `Sleep`, bei `sync globals`; mit `#nosync` nur bei `sync globals`). Das Bild
gibt das Programm am Ende des Zyklus als Kopie an den Thread weiter. Es gibt also keinen geteilten Speicher und keine Kopien der Objekte.

**macOS.** Dort dürfen Fenster nur auf dem Hauptthread leben. Ein gestarteter Manager hat deshalb einen Thread, der nur den **Takt** gibt: etwa 60-mal je Sekunde bittet er
das Programm um einen Zyklus, und das Programm öffnet, pumpt und zeigt die Fenster an seinen sicheren Punkten selbst (wie bei `Run`, nur ohne Blockieren). Für das Programm sieht
das genauso aus wie mit eigenem Thread: `Show` kehrt zurück, die Ereignisse kommen an den sicheren Punkten, am Ende wartet es. Nur: rechnet das Programm lange ohne sicheren Punkt,
steht das Fenster so lange (anderswo zeigt der Thread des Managers dann wenigstens das letzte Bild). In der VM schaltet `FIRE_WINDOW_COOPERATIVE=1` das auch auf anderen
Systemen ein, nativ `-D FIRE_WINDOW_COOPERATIVE` (zum Testen).

**Programmende.** Solange ein gestarteter Manager offene Fenster hat, endet das Programm nach seiner letzten Anweisung nicht: es wartet und macht die Zyklen, bis die Fenster zu
sind (ein `terminate` beendet es trotzdem). So reicht für ein Fensterprogramm:

```
#import "ui"
var fb = new Framebuffer(320, 200)
var win = new Window(fb, "Hallo")
var ui = new UI.Root(fb, win)
ui.Add(new UI.Label("Hallo", 20, 20))
win.Show()                  // oder ui.Show(); das Programm wartet am Ende, bis das Fenster zu ist
```

Nativ schaltet ein Programm, das `Start` (also auch `Show`) benutzt, die fire-Threads ein (GIL, sichere Punkte); ein Programm, das nur `Run`/`Tick` nimmt, bleibt ohne.

## VSync und die Dauer von `Tick`

`Tick` zeigt den Framebuffer an. Mit **VSync** (Vorgabe, `window.VSync`) wartet jedes Tick auf die Bildwiederholung des Monitors: bei 60 Hz dauert es 16,7 ms, egal wie wenig
gezeichnet wurde. Das ist gewollt für Animationen (ein Durchlauf = ein Bild) und Warteschleifen (`while (win.Tick()) { ... }` belastet den Prozessor kaum), hat aber eine Falle: eine Zeichenschleife mit EINEM Tick je
Durchlauf braucht bei 256 Durchläufen 256 x 16,7 ms = 4,3 s, obwohl das Zeichnen selbst nur wenige Millisekunden dauert (gemessen: 256 x `Print` + `Tick` ohne VSync in ~10 ms). Abhilfe: seltener `Tick` rufen (zum Beispiel
einmal nach der Schleife) oder `win.VSync = false` setzen, dann kehrt `Tick` sofort zurück - bei einer Schleife, die dann ungebremst läuft; wer animiert, bremst sie selbst (`Sleep`) oder lässt VSync an.

## Fenstergröße ändern (`AutoResize`)

Ein Fenster darf vom Nutzer in der Größe geändert werden. Ohne weiteres (Vorgabe) wird der Framebuffer dann auf das Fenster **gestreckt**. Mit `window.AutoResize = AutoResizeMode.Trivial` (oder `Fluent`) bekommt der Framebuffer stattdessen genau die neue
Größe des Fensters - das Bild wird nicht gestreckt, die Mauspositionen sind Pixel des Framebuffers 1:1, und das Programm zeichnet in der neuen Größe neu. Dazu:

- `framebuffer.Resize(breite, höhe)` (auch von Hand zu rufen) liefert `true`, wenn die Größe **gültig** ist: beide Seiten von 1 bis 16384 und höchstens 64 Millionen Pixel. Eine ungültige Größe lässt den Framebuffer
  unverändert und liefert `false` - ein minimiertes Fenster meldet zum Beispiel die Größe 0 und wird einfach übergangen. Der Inhalt bleibt oben links erhalten, was dazukommt ist durchsichtig (RGBA) bzw. Index 0 (Palette);
  Modus, Palette und durchsichtiger Index bleiben. Ein `Renderer` auf dem Framebuffer folgt der neuen Größe (Zeilen/Spalten für `Print`, der Cursor wird ins Raster zurückgeholt). Wer sich Zeiger auf die Pixel
  gemerkt hat (`unsafe`), holt sie nach einem Resize neu.
- Das Ereignis `EventType.Resize` (4) meldet die neue Größe des Fensters: in der Warteschlange `[4, breite, höhe]`, als Callback `window.RegisterResize(func (int w, int h) => { ... })`. Bei `AutoResize` hat der
  Framebuffer die Größe schon, wenn das Ereignis ankommt (und ist sie ungültig, behält er die alte).
- VM und natives Backend verhalten sich gleich (`__GRPHFbResize`, `__GRPHWinSetAutoResize`/`GetAutoResize`; die Plattform liefert `FIRE_EV_RESIZE` mit `width`/`height`).

`AutoResize` ist die Aufzählung `AutoResizeMode` (in der Brücke 0, 1, 2):

| Wert | Bedeutung |
| --- | --- |
| `None` (0, Vorgabe) | der Framebuffer behält seine Größe, das Bild wird auf das Fenster gestreckt |
| `Trivial` (1) | der Framebuffer folgt dem Fenster, sobald das Ereignis `Resize` ankommt. Auf Windows läuft das Programm während des Ziehens an der Kante nicht weiter (Windows hält den Aufrufer von `DispatchMessage` in einer eigenen Schleife fest); das Bild erscheint neu, wenn der Nutzer loslässt (bei Zwischenschritten des Systems davor) |
| `Fluent` (2) | wie `Trivial`, und der Zyklus des Fensters (`OnCycle`: Ereignisse verteilen, die Oberfläche neu anordnen, zeichnen und zeigen) läuft **auch während des Ziehens** weiter ("live resize") |

`Fluent` hängt von der Plattform ab: **Windows** (Anzeige `win32`): die Größenschleife von `DefWindowProc` ruft aus `WM_SIZE`/`WM_SIZING` und einem 16-ms-Zeitgeber (`WM_ENTERSIZEMOVE` bis `WM_EXITSIZEMOVE`) den Zyklus
des Fensters (`FIRE_DISPLAY_LIVE_RESIZE`, `fire_display_setLive`; höchstens alle 12 ms, nicht verschachtelt - ein Rückruf, der selbst `Tick` ruft, löst keinen zweiten Lauf aus) - nur für Fenster, die das Programm
selbst treibt (`Tick`, `Run` im Programm-Thread); ein Fenster, das ein gestarteter Manager-Thread zeigt (`Show` ohne `Run`), verhält sich wie `Trivial`. **X11 und Wayland**: die Ereignisse kommen auch während des Ziehens, `Fluent`
ist dort gleich `Trivial`. **macOS** (Cocoa läuft in einer eigenen Verfolgungsschleife), Browser und die übrigen Anzeigen: wie `Trivial`. Der Test ohne Fenstersystem: mit `FIRE_DISPLAY=headless` löst `window.Fullscreen = true`
ein Resize auf die Bildschirmgröße (`FIRE_DISPLAY_SCREEN=BxH`, Vorgabe 1920x1080) aus, `false` bringt die alte Größe zurück (`packages/windows/testing/window_tests.fire`).

Die UI-Bibliothek schaltet `AutoResize` selbst ein (siehe [User interfaces](../ui/README.md), "Fenstergröße"): `Fluent`.


`window.SetSize(breite, höhe)` gibt dem Fenster selbst eine neue Größe in Bildschirmpixeln (vor dem ersten Zeigen: die Größe, mit der es aufgeht); der Framebuffer behält seine, mit `AutoResize` (`Trivial`, `Fluent`) folgt er.

`window.Resizable` (Vorgabe `true`), `MinWidth`, `MinHeight`, `MaxWidth`, `MaxHeight` (Pixel des Inhalts wie bei `SetSize`; 0 = keine Grenze, negativ zählt als 0) begrenzen, was der Nutzer am Fenster ziehen darf; die Werte lassen sich vor dem Zeigen und bei offenem Fenster setzen, Lesen gibt den zuletzt gesetzten Wert. Ist die größte Größe kleiner als die kleinste, gewinnt die kleinste. `SetSize` wird in die Grenzen geklemmt (auch vor dem ersten Zeigen: die Größe, mit der das Fenster aufgeht; mit `AutoResize` folgt dann der Framebuffer); ein offenes Fenster außerhalb neuer Grenzen wird hineingeholt und meldet ein `EventType.Resize`. Vollbild kennt keine Grenzen. VM und natives Backend verhalten sich gleich (`__GRPHWinSetLimits`, ein Aufruf mit allen fünf Werten; `fire_win_WinSetLimits` in `fire_bridge_windows.h`, die Anzeige bekommt `fire_display_setLimits`, `FIRE_DISPLAY_LIMITS`): Windows `WM_GETMINMAXINFO` und ohne `WS_THICKFRAME`/`WS_MAXIMIZEBOX`, X11 `WM_NORMAL_HINTS` (`PMinSize`/`PMaxSize`) und `_MOTIF_WM_HINTS`, Wayland `xdg_toplevel.set_min_size`/`set_max_size`, macOS `contentMinSize`/`contentMaxSize` und die Stilmaske ohne Größenändern; Browser und Anzeigen ohne `FIRE_DISPLAY_LIMITS` (win16, dos, none) behalten die Werte und klemmen nur `SetSize` (die Brücke tut das selbst). Die headless-Anzeige klemmt `SetSize`, die Öffnungsgröße und die Größe eines offenen Fensters; Größenereignisse, die ein Host einspeist, bleiben unverändert.

`SystemTheme.Current()` sagt, wie Programme auf dem Desktop aussehen sollen: `Scale` (1.5 = 150 %), `Dark`, `Accent` (0xRRGGBB), `Font` (die erste installierte Schrift der Oberfläche, `""` = keine),
`FontSize` (logische Pixel) und `Embedded` (ein Board ohne Desktop). Die UI-Bibliothek nutzt es von selbst ([User interfaces](../ui/README.md) "Systemaussehen"); `FIRE_SYSTEM_THEME=off` schaltet die Abfrage ab.

## Touchscreen und Joystick

Das Fenster meldet neben Maus und Tastatur auch Finger und Joysticks (VM und native Programme gleich). Die Ereignisse kommen wie die anderen über die Warteschlange (`window.EnableEvents()`, `NextEvent()`) oder als Callback
(`RegisterTouchDown(...)` usw.):

| Ereignis | `EventType` | Warteschlange | Callback |
|---|---|---|---|
| Finger setzt auf / bewegt sich / hebt ab | `TouchDown` 16, `TouchMove` 17, `TouchUp` 18 | `[typ, finger, x, y, druck]` | `(int finger, float x, float y, float druck)` |
| Achse | `JoystickAxis` 32 | `[typ, joystick, achse, stellung]` | `(int joystick, int achse, float stellung)` |
| Knopf gedrückt / losgelassen | `JoystickButtonDown` 33, `JoystickButtonUp` 34 | `[typ, joystick, knopf]` | `(int joystick, int knopf)` |
| Kreuz (Hat) | `JoystickHat` 35 | `[typ, joystick, hat, richtungen]` | `(int joystick, int hat, int richtungen)` |
| angesteckt / abgezogen | `JoystickAdded` 36, `JoystickRemoved` 37 | `[typ, joystick]` | `(int joystick)` |

- Fingerpositionen sind Pixel des Framebuffers (wie die Maus); `finger` unterscheidet mehrere gleichzeitige Finger, `druck` geht von 0 bis 1 (Geräte ohne Druckmessung melden 1).
- Eine Achse steht von -1 bis 1 (0 ist die Mitte; die Ruhelage kann um ein paar Prozent daneben liegen - eine Totzone ist Sache des Programms). `richtungen` beim Kreuz ist eine Bitmaske: 1 oben, 2 rechts, 4 unten, 8 links, 0 Mitte.
- `joystick` ist die Nummer des Geräts, solange es angesteckt ist. Alle Geräte, die schon beim Start da sind (und später angesteckte), werden geöffnet und melden `JoystickAdded`. Ohne Joystick-Treiber öffnet sich das Fenster trotzdem.
- `window.TouchMouse` (Vorgabe `true`): die Anzeige macht aus einem Finger zusätzlich Mausereignisse, ein Programm, das nur auf die Maus hört, ist so auch mit dem Finger bedienbar. Mit `false` kommen nur die Touch-Ereignisse
  (die UI-Bibliothek schaltet es aus und wertet die Finger selbst aus, siehe [User interfaces](../ui/README.md) "Bedienung").
- In C liefert die Anzeige `FIRE_EV_TOUCH_*` und `FIRE_EV_JOY_*` (Felder `finger`, `pressure`, `joystick`, `index`, `value`, `x`, `y`); ein Board-Paket ohne Touchscreen oder Joystick meldet sie einfach nicht.

## Drag & Drop aus anderen Programmen, Zwischenablage

Was der Nutzer aus einem anderen Programm auf das Fenster zieht (Dateien aus dem Dateimanager, Text aus einem Browser), kommt als Ereignis an - in der Warteschlange oder als Callback:

| Ereignis | `EventType` | Warteschlange | Callback |
|---|---|---|---|
| Dateien fallen gelassen | `DropFiles` 40 | `[typ, pfade (string[]), x, y]` | `window.RegisterDropFiles(func (any pfade, float x, float y) => ...)` |
| Text fallen gelassen | `DropText` 41 | `[typ, text, x, y]` | `window.RegisterDropText(func (string text, float x, float y) => ...)` |
| etwas wird über das Fenster gezogen | `DragHover` 42 | `[typ, x, y]` | `window.RegisterDragHover(func (float x, float y) => ...)` |
| es verlässt das Fenster, ohne fallen gelassen zu werden | `DragLeave` 43 | `[typ]` | `window.RegisterDragLeave(func () => ...)` |

- Mehrere Dateien eines Zugs kommen in einem Ereignis; die Position ist in Pixeln des Framebuffers.
- `DragHover` kommt, solange etwas aus einem anderen Programm über dem Fenster ist (bei jeder Bewegung), `DragLeave`, wenn es das Fenster wieder verlässt, ohne fallen
  gelassen zu werden. Was gezogen wird, sagt das Betriebssystem erst beim Drop.
- Die UI-Bibliothek reicht die Drops an das Element darunter weiter ([User interfaces](../ui/README.md) "Drag & Drop").

**Aus dem Fenster heraus** zieht `window.StartDrag(text, dateien)` einen Text und/oder Dateien (ihre Pfade: `string[]` oder eine `List`; `undefined`: keine) in ein anderes Programm - einen
Dateimanager, einen Editor, einen Browser. Das Programm ruft es auf, während eine Maustaste gehalten wird (typisch: der Zeiger verlässt bei einem eigenen Ziehen das Fenster - die Anzeige meldet die Maus
außerhalb weiter, solange die Taste gedrückt ist; die UI-Bibliothek tut das von selbst, [User interfaces](../ui/README.md) "Drag & Drop"). Der Aufruf kehrt zurück, wenn der Nutzer loslässt:

| Rückgabe | |
|---|---|
| `0` | nichts geschah: kein Programm nahm es, der Nutzer brach mit Escape ab, keine Taste war gedrückt - oder die Plattform kann es nicht |
| `1` | das andere Programm hat es kopiert |
| `2` | es hat es verschoben (ein Dateimanager hat die Dateien verschoben: das Programm kann sie vergessen) |

`window.CanStartDrag()` sagt vorher, ob die Plattform ein solches Ziehen überhaupt übernehmen kann: `true` unter Windows und X11 (die Anzeigen `win32` und `x11`) und unter Wayland, sobald die Verbindung bereit ist, `false` unter macOS, ohne Bildschirm (`FIRE_DISPLAY=headless`), ohne Desktop (`fire_display_none.h`) und solange das Fenster nicht
offen ist; ein eigenes Board-Package ohne `FIRE_DISPLAY_CAN_START_DRAG` sagt ebenfalls `false`. Die UI-Bibliothek lässt ein Ziehen dann im Fenster weiterlaufen, statt es beim Verlassen zu beenden.

- **Windows**: OLE (`DoDragDrop`) mit einem eigenen `IDataObject` - der Text als `CF_UNICODETEXT`, die Dateien als `CF_HDROP` - und einer `IDropSource`; in C (die COM-Objekte als
  Strukturen mit ihren Funktionstabellen, `ole32.dll` wird beim ersten Ziehen geladen). `DoDragDrop` ist modal und
  holt die Nachrichten des Threads selbst ab, bis losgelassen wird. Angeboten werden Kopieren und Verschieben; welches, entscheidet das Ziel (und die Tasten).
- **X11**: das XDND-Protokoll als Quelle (Version 5: `XdndEnter`/`XdndPosition`/`XdndLeave`/`XdndDrop` an das Fenster mit `XdndAware` unter dem Zeiger, `XdndStatus`/`XdndFinished` zurück; die
  Auswahl `XdndSelection` gehört dem Fenster und liefert `text/uri-list`, `text/plain;charset=utf-8`, `UTF8_STRING` und `text/plain`). Kopieren, mit Umschalt Verschieben. libX11 wird zur Laufzeit
  geladen (ohne X11 - ein Board - gibt es eben kein Ziehen). Die Schleife benutzt die Verbindung der Anzeige, während die Fenster keine Ereignisse abholen: sie
  nimmt nur die Antworten des Ziels und die Anfragen nach den Daten aus der Warteschlange, alles andere bleibt für die Anzeige. Den Zeiger hält der Druck, mit dem das Ziehen begann (der implizite
  Grab der Taste): die Schleife fragt den Server, wo der Zeiger ist und welche Tasten gedrückt
  sind, bis losgelassen wird; Escape bricht ab.
- **Wayland**: `wl_data_device.start_drag` mit einer eigenen `wl_data_source` (`text/uri-list`, `text/plain;charset=utf-8`, `UTF8_STRING`, `text/plain`; Kopieren und
  Verschieben, welches, entscheidet das Ziel bzw. der Compositor). Den Zug kann nur beginnen, wer die Seriennummer des Tastendrucks kennt, der den Zeiger hält. Deshalb hört
  fire auf der Verbindung der Anzeige (`wl_display`) mit einer eigenen Warteschlange selbst mit: ein eigener `wl_seat`, ein eigener `wl_pointer` (der Compositor meldet jeden Tastendruck allen Zeigern des
  Programms) und der `wl_data_device_manager`; nach jedem Abholen der Ereignisse nimmt die Anzeige diese Warteschlange dran. libwayland-client wird zur Laufzeit geladen. Während des Ziehens
  gehört der Zeiger dem Compositor (die Anzeige bekommt ein Verlassen und lässt ihre Tasten los).
- **macOS**, der Browser, Boards: noch kein Ziehen nach außen (`0`).
- Ein Fenster, das der Thread seines Managers zeigt (`Show`), zieht auf diesem Thread - dem, dem das Fenster des Betriebssystems gehört; das Programm wartet auf die Antwort (nativ ohne die GIL,
  die anderen Threads des Programms laufen weiter).
- In C: `fire_display_startDrag(fenster, text, pfade)` der Anzeige (`fire_display_c.h`; die Pfade zeilenweise), umgesetzt in `fire_dragout.h` für die Anzeigen
  von Win32, X11 und Wayland (mit dem Fenster des Betriebssystems); eine Anzeige ohne Desktop sagt `0`. Ein eigenes Board-Paket, das die Funktion
  nicht hat, bekommt ebenfalls `0`.

Die **Zwischenablage** des Desktops (Text, Bilder, Dateien) gehört zu `#import "windows"`. Sie hält eine Sache zur Zeit: ein Bild hineinlegen nimmt den Text heraus.

| | |
|---|---|
| `Clipboard.GetText()` | der Text in der Zwischenablage, `""` wenn keiner da ist (oder etwas anderes, etwa ein Bild) |
| `Clipboard.SetText(text)` | legt Text hinein; `false`, wenn der Desktop ablehnt |
| `Clipboard.HasText` | liegt Text darin? |
| `Clipboard.GetImage()` | das Bild darin als neuer Framebuffer (RGBA, oder mit der Palette der Datei), `undefined`, wenn keins da ist |
| `Clipboard.SetImage(fb)` | legt den Framebuffer als Bild hinein (als PNG, unter Windows auch als BMP/`CF_DIB`); `false`, wenn der Desktop ablehnt |
| `Clipboard.HasImage` | liegt ein Bild darin? |
| `Clipboard.GetFiles()` | die Pfade der Dateien darin (was ein Dateimanager kopiert; `text/uri-list`, unter Windows `CF_HDROP`), ein leeres Array, wenn keine da sind |
| `Clipboard.SetFiles(pfade)` | legt Pfade hinein (`string[]` oder eine `List`), zum Einfügen in einem Dateimanager |
| `Clipboard.HasFiles` | liegen Dateien darin? |

Sie braucht kein offenes Fenster. Ohne Desktop - ein Board, die headless-Anzeige - hat das Programm eine eigene Zwischenablage,
die innerhalb des Programms genauso funktioniert. Zugriffe auf die Zwischenablage und das Abholen der Fenster-Ereignisse schließen sich gegenseitig aus (unter X11 wartet die Anzeige auf die Antwort des
Besitzers der Zwischenablage, indem sie selbst Ereignisse abholt). Ein Programm ohne Fenster beantwortet die Fragen anderer Programme nach dem, was es hineingelegt hat, während es `Clipboard`
aufruft (dort holt die Anzeige die Ereignisse der Zwischenablage ab). Was ein anderes Programm vor dem Start kopiert hat, ist beim ersten Zugriff da (VM und nativ). Unter Windows
sprechen VM und nativer Build für Dateilisten mit der Zwischenablage von Windows (`CF_HDROP`, wie der Explorer beim Kopieren von Dateien).

In C: `fire_display_clipboardSet/Get/Has` (Text), `fire_display_clipboardGetImage/SetImage/HasImage` und `GetFiles/SetFiles/HasFiles` der Anzeige (`fire_display_c.h`; ohne Desktop die eigene
des Programms), die Drops als `FIRE_EV_DROP_FILES`/`FIRE_EV_DROP_TEXT` mit `data` (Pfade zeilenweise bzw. der Text), das Schweben als `FIRE_EV_DRAG_HOVER`/`FIRE_EV_DRAG_LEAVE`
(siehe [UI_PLATFORM](UI_PLATFORM.md)).
