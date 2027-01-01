# Plattformschicht, Effekte und Beschleunigung

Wie fire Fenster, Eingaben und Grafik auf allen Zielen betreibt: die Anzeigen je Betriebssystem, wie die VM sie benutzt, Schatten und Materialien, die Beschleunigung mit Vulkan. Für
Benutzer: [Windows and appearance](../ui/windows.md), [Graphics](../graphics/README.md). Die Grafikschicht selbst: [GRAPHICS_LAYER](GRAPHICS_LAYER.md).

Inspiration war [Raven](https://github.com/oscar-soirey/Raven) (Apache-2.0): die Aufteilung der Plattformschichten, das Laden optionaler Bibliotheken zur Laufzeit, die
Blur-Pyramide. **Code ist nicht übernommen.** Raven steht in der About-Box.

## Leitlinien

1. **Eine Implementierung, in C.** Fenster, Eingaben, Präsentation und Grafik gibt es nur einmal. Die VM benutzt dieselben C-Bibliotheken wie ein natives Programm; beide verhalten sich
   damit zwangsläufig gleich.
2. **Minimale Abhängigkeiten.** Gelinkt wird nur, was das Betriebssystem immer hat (user32/gdi32; Cocoa/QuartzCore; libc). Alles andere wird zur Laufzeit geladen (dwmapi, libX11/libXext,
   libwayland-client, libxkbcommon, Vulkan): ein Programm startet auch, wenn es fehlt, und fällt zurück.
3. **Software ist die Referenz.** Der Software-Renderer ist vollständig und läuft auf dem ESP32. Die GPU ist eine Beschleunigung mit demselben Verhalten; kleine Abweichungen der Pixel
   sind erlaubt.
4. **Sparsam von Grund auf.** Der Grundstil ist flach und billig. Glas und Acryl sind eine Schicht darüber, die sich abschalten lässt; ohne sie sieht die Oberfläche fertig aus.
5. **Die Nummern bleiben.** Tasten- und Scancodes, Modifier-Bits, Maustasten und System-Cursor behalten ihre Werte (`UI.Keys`, `UI.Cursor`); jede Anzeige übersetzt.

## Die Plattformschicht

Die Grenze ist `packages/windows/native/fire_display_c.h`: ihr Kopf beschreibt jede Funktion, die eine Anzeige hat oder haben kann (Optionales meldet sie mit einem Define wie
`FIRE_DISPLAY_FULLSCREEN`). `fire_bridge_windows.h` spricht nur mit ihr. Die Anzeigen in `packages/windows/native/`:

| Datei | Ziel | Fenster und Eingabe | Framebuffer zeigen | Gelinkt / zur Laufzeit |
|---|---|---|---|---|
| `fire_display_win32.h` | Windows | `CreateWindowExW`, Per-Monitor-DPI v2, `WM_CHAR`/IMM32 | DirectComposition (`fire_display_dcomp.h`), sonst GDI | user32, gdi32 / dwmapi, shcore, d3d11, dcomp |
| `fire_display_x11.h` | Linux, BSD | Xlib, XInput2 für Touch, XIM | MIT-SHM (`XShmPutImage`), sonst `XPutImage` | - / libX11, libXext, libXi, libXcursor |
| `fire_display_wayland.h` | Linux | xdg-shell, xdg-decoration, fractional-scale, text-input-v3 | `wl_shm` (zwei Puffer, ein dritter bei Bedarf) | - / libwayland-client, libxkbcommon |
| `fire_display_cocoa.h` | macOS | NSApplication/NSWindow/NSView über die objc-Runtime aus C (`objc_msgSend`), NSTextInputClient | `CALayer.contents` = CGImage | Cocoa, QuartzCore |
| `fire_display_web.h` | wasm | ein `<canvas>`, Pointer-/Keyboard-Events | `putImageData` | - |
| `fire_display_headless.h` | Tests, Server, Hosts | Fenster sind nur Größen, Ereignisse werden eingespeist | die Pixel bleiben abrufbar | - |
| `fire_display_dos.h`, `fire_display_win16.h` | [alte PCs](../targets/dos.md) | | | |
| `fire_display_none.h` | ein Board ohne Bildschirm | `new Window` wirft | | |

* **Linux:** `fire_display_desktop.h` wählt zur Laufzeit: Wayland, wenn `WAYLAND_DISPLAY` gesetzt ist und die Bibliothek lädt, sonst X11. Die Wayland-Protokolle liegen als kleine,
  selbst geschriebene Tabellen vor (kein wayland-scanner beim Bau). Ohne serverseitige Dekoration (GNOME) zeichnet die Anzeige eine eigene, schlichte Titelleiste.
* **macOS:** Fenster leben auf dem Hauptthread; darum gibt der Thread eines Fenster-Managers dort nur den Takt vor ([GRAPHICS_LAYER](GRAPHICS_LAYER.md)).
* **IME:** eine Komposition ist das Ereignis `FIRE_EV_TEXT_EDITING` (Text, Cursor, Auswahl), fertiger Text `FIRE_EV_TEXT_INPUT`. Das Programm meldet die Position des Eingabecursors
  (`fire_display_setTextInputRect`), damit das Kandidatenfenster dort erscheint.
* **Joysticks:** `fire_display_joystick.h` (Linux js, XInput, GameController, Gamepad-API).
* **Audio** ist die Sache des Pakets `audio`.
* **Ein Board mit Bildschirm** bringt in seinem Paket ein eigenes `fire_display.h`; `fire_display_headless.h` ist das einfachste vollständige Beispiel.

**Was geprüft ist**: X11 unter Xvfb, Wayland unter weston, Win32 unter Wine, Web in Chromium. **Nicht auf echter Hardware gelaufen**: Cocoa (nur Syntax) und Joysticks (nur übersetzt).
macOS kann nichts aus dem Fenster ziehen und präsentiert immer das ganze Bild. Unter Wayland hört das Ziehen nach außen (`fire_dragout.h`) auf einer Verbindung: mit mehreren
Fenstern auf verschiedenen Threads nur für das erste.

## Die VM

* **Eine Bibliothek für beide Pakete** (`libfire_gfx`, `native/forge/build/pkglib.c`): die Brücken von `graphics` und `windows` und die Anzeige. Sie hat einen Zustand je Prozess: ihre
  Framebuffer, Fenster, die Anzeige. Gepackte Programme tragen sie in ihrer Payload.
* **Rückrufe** (`native/abi/fire_pkg_abi.h`): ein Lambda geht als Handle hinüber (`FIRE_LAMBDA`); die Bibliothek ruft es mit `fire_host.call_lambda` zurück - auf dem Thread der VM sofort,
  von einem anderen Thread am nächsten sicheren Punkt. `request_service` lässt die VM `fire_pkg_service` der Bibliothek auf ihrem Thread aufrufen (die Zyklen der Fenster-Manager),
  `hold` hält das Programmende auf.
* **Ein Host kann die Fenster eines Programms übernehmen** (`native/abi/fire_gfx_host.h`): mit `FIRE_DISPLAY_SHM=<datei>` zeichnet ein Programm seine Fenster in eine Datei, die beide
  Prozesse einblenden, und bekommt seine Ereignisse von dort. So zeigt spark die Entwurfsansicht und die laufende Ansicht eines Programms (`packages/ui.host`, [Host](../ui/host.md)).
* **Kein stummes Scheitern:** gibt es keine Anzeige, wirft `new Window` mit dem Grund; kann die Anzeige ein Fenster nicht öffnen, gilt es als geschlossen (`Tick` ist `false`), und die
  Fehlerausgabe sagt es.
* **Eine Windows-DLL braucht jedes Symbol**: ein `.so` bemerkt undefinierte Symbole erst beim Aufruf, unter Windows bricht der Link ab.

## Zeichnen mit Effekten (`fire_gfx_fx.h`)

* **Abgerundete Rechtecke** mit Antialiasing (Füllung und Umriss): Abdeckung analytisch je Pixel, nur an den Kanten.
* **Schatten:** die Maske auf 1/2 bzw. 1/4 der Größe weichgezeichnet, bilinear gestreckt, im Cache; gezeichnet wird nur der Ring um das Rechteck.
* **Blur:** verkleinern, zweimal Box-Blur mit gleitender Summe (Kosten unabhängig vom Radius), bilinear zurück.
* **Materialien** (`Renderer.DrawMaterial`, `MaterialKind`, `MaterialOptions`): **Glas** (kleiner Blur, leicht angehobene Sättigung, dezente Tönung, Haarlinie, feiner Lichtrand), **Acryl** (stärkere
  Tönung und ein festes, feines Korn), Tönung ohne Blur.
* Halbtransparente Spannen mischen zwei Kanäle je 32-Bit-Wort, bitgleich zu `fire_gfx_mix`.

**In `ui`:** Radien 4/8 px, Fokus als Akzentrand, Menüs auf Acryl mit feinem Schatten (im Cache, neu nur, wenn der Hintergrund neu gezeichnet wurde).

* **Schalter:** `UI.Effects.Glass`/`Transparency` und `root.Glass`/`Transparency`. Ohne Glas wird aus dem Blur eine Tönung, ohne Transparenz werden die Flächen deckend. Der Standard folgt dem System
  (`SystemTheme.Transparency`: Windows `EnableTransparency`, macOS `reduceTransparency`, Browser `prefers-reduced-transparency`; auf einem Board aus).
* **Fenster-Hintergrund** (`root.WindowBackdrop`, `fire_display_setBackdrop`): Mica und Acryl unter Windows, `NSVisualEffectView`, `_KDE_NET_WM_BLUR_BEHIND_REGION`, `ext-background-effect`. Die
  Anzeige sagt, was sie erreicht hat; ohne Unterstützung bleibt das Fenster deckend (hinter das Fenster kann ein Programm nicht sehen).
  Rahmen und Mica folgen dem Aussehen des Programms, nicht dem des Systems (`Window.Dark`; `UI.Root` setzt es).
* **Nur Geändertes präsentieren:** `Window.PresentArea(x, y, w, h)` (`fire_display_presentArea`). `UI.Root` meldet sein geändertes Rechteck selbst; `root.PartialPresent = false` ist für Programme,
  die zusätzlich selbst in den Framebuffer zeichnen. Ein leeres Rechteck kostet auf dem Desktop (X11, Wayland, Windows) keine Kopie des Framebuffers.
* **Schleifen ohne `PresentArea`** (`while (win.Tick())`): der Framebuffer zählt, was in ihn schreibt (`changes`, `fire_gfx_fbCpu(fb, 1)` und die Palette). Ist der Zähler beim nächsten Zyklus
  derselbe, gilt das Rechteck als leer. Eine neue Stelle in C, die Pixel anfasst, ruft `fire_gfx_fbCpu(fb, 1)` - sonst erscheint ihr Bild nicht.
* **Wayland** (`fire_display_wayland.h`): ein Zyklus ohne Änderung kopiert nichts, hängt keinen Puffer an und schickt kein `commit`; den Takt von 1/60 s hält dann eine Uhr statt des
  Frame-Callbacks. Ein ganzes Bild wird Zeile für Zeile mit dem letzten verglichen, nur die geänderten Zeilen werden kopiert und als `damage_buffer` gemeldet - auch bei gestrecktem Inhalt und
  Skalierung. Jeder Puffer merkt sich, was ihm seit seinem letzten Bild fehlt. Ein dritter Puffer entsteht erst, wenn der Compositor beide hält; ist keiner frei, bleibt der Schaden
  stehen und das Bild kommt mit dem nächsten `release`.
* **Ruhe:** `Window.Rest(ms)` und darüber `root.IdleRest`: die Schleife wartet auf das nächste Ereignis, wenn alle Fenster des Managers es sagen.

## Beschleunigung mit Vulkan

`packages/graphics/native/fire_gfx_gpu.h`. `Framebuffer.Accelerated` schaltet sie je Framebuffer ein (`Framebuffer.GpuError()` sagt, warum nicht), `FIRE_GFX_GPU=1` für jeden RGBA-Framebuffer
(`cpu` nimmt auch ein CPU-Gerät wie lavapipe). Auf Boards, im Browser und ohne Vulkan bleibt alles Software.

* **Vulkan zur Laufzeit** geladen, nichts gelinkt. Die Deklarationen (`fire_gfx_vk.h`) erzeugt `packages/graphics/native/tools/make_gfx_vk.py` aus `vulkan_core.h`, die Shader (`fire_gfx_shaders.h`, SPIR-V)
  `packages/graphics/native/shaders/build.sh`.
* **Zwei Kopien, ein Abgleich:** `fire_gfx_fbCpu(fb, writes)` steht vor jedem Lesen und Schreiben der CPU. Hat die GPU seit dem letzten Abgleich gezeichnet, holt er die Pixel zurück - nur das
  Rechteck, das sie gezeichnet hat; schreibt die CPU, lädt der nächste GPU-Befehl ihr Bild vorher hoch. **Eine neue Stelle in C, die Pixel anfasst, braucht diesen Aufruf.** Ohne Zwilling kostet er
  einen Vergleich.
* **Formen** sind ein Instanz-Quad je Form mit derselben Abstandsfunktion wie `fire_gfx_fx.h`. **Text** kommt aus einem Atlas (2048×2048, ein Byte Abdeckung je Pixel); ist er voll, wird erst
  gezeichnet, was ihn noch braucht, dann fängt er neu an. **Blits**: eine RGBA-Quelle bekommt selbst einen Zwilling; der Shader wählt das Quellpixel wie `fire_gfx_blit`.
  **Schatten**: die Maske macht die Software einmal, sie liegt im Atlas. **Blur und Materialien** rechnen die Shader ganzzahlig in denselben Schritten wie die Software.
* **Software bleiben** Palettenquellen, ein Framebuffer in sich selbst, die Konsolenausgabe (`Print`, Scrollen) und Masken, die nicht in den Atlas passen.
* **Reihenfolge über mehrere Framebuffer:** Zwillinge mit offener Arbeit stehen in einer Liste in der Reihenfolge ihres ersten Befehls. Ein Lauf führt erst die vor ihm aus (sie lesen ihn womöglich
  noch im alten Zustand); die nach ihm warten.
* **Ein Schloss:** Programm-Thread (Zeichnen, Kopieren) und Fenster-Threads (Präsentieren) teilen sich die eine Queue; jeder Presenter hat seinen eigenen Command-Pool.

**Direkt ins Fenster, ohne Zurücklesen.** Zeigt ein Fenster einen beschleunigten Framebuffer, kopiert das Veröffentlichen eines Frames ihn auf der GPU in das Bild seines Presenters, und der Thread des
Fensters bringt es über eine Swapchain auf den Schirm (`fire_present_fn`, derselbe Weg wie scene3d DirectDrawing). Die ersten Frames gehen zusätzlich als Pixel mit, bis das Fenster einen von der
GPU gezeigt hat (es nimmt den Presenter vielleicht nicht an). Ein Presenter, der scheitert, gibt das Fenster zurück.

* **Transparenter Hintergrund:** der Frame wird beim Kopieren vormultipliziert, die Swapchain mischt mit `PRE_MULTIPLIED`. Eine Fläche, die so nicht mischen kann, bekommt diese Frames als Pixel. Unter X11
  nimmt ein 32-Bit-Fenster ohne `PRE_MULTIPLIED` (z. B. NVIDIA) `INHERIT`; ein 24-Bit-Fenster kann nicht durchscheinen.
* **Grenzen:** zeichnet die Wayland-Anzeige ihre eigene Titelleiste, gibt sie das Fenster keinem Presenter - die Leiste liegt im Puffer der Fläche (`FIRE_WAYLAND_CSD=0` lässt sie weg). Zeigen zwei Fenster
  denselben Framebuffer, bekommt das zweite die Pixel.
* **Windows: DirectComposition** (`fire_display_dcomp.h`; Windows 8 und später, `FIRE_DCOMP=0` schaltet sie ab). Jedes Fenster bekommt beim Anlegen `WS_EX_NOREDIRECTIONBITMAP` und zeigt *alle* Frames über ein
  Visual mit einer Composition-Swapchain; DWM mischt, auch Mica und Acryl. Die Pixel der CPU gehen nur im geänderten Bereich in eine D3D11-Textur. Ein GPU-Presenter bekommt das Fenster als `FIRE_NATIVE_DCOMP`
  (`fire_dcomp_bridge` in `fire_pkg_abi.h`): Vulkan importiert die geteilte Textur (`VK_KHR_external_memory_win32`, gleicher Adapter über die LUID) und kopiert den Frame hinein.
  **Warten auf die GPU**: der Thread schläft, bis die Queue ein Ereignis setzt (`IDXGIDevice2.EnqueueSetEvent`), er dreht sich nicht mehr mit `Sleep(0)`; die Vulkan-Presenter warten in
  `vkWaitForFences` und im blockierenden `vkAcquireNextImageKHR`.
  **Rückfälle**: ohne DirectComposition (Windows 7, Wine) oder wenn sie scheitert, wird das Fenster ohne den Stil angelegt und mit GDI gezeigt; geht das Device verloren, ist sie für den
  Prozess aus. COM in C läuft über Vtable-Plätze; `packages/windows/native/tools/check_dcomp.sh` vergleicht Plätze, GUIDs und Strukturen mit dem SDK von MinGW.

**Prüfen, welcher Weg es ist:** `Window.PresentPath()` und `Framebuffer.GpuReadbacks()` (nach den ersten Frames darf die Zahl nicht mehr steigen); `docs/spec/checks/windows_present.fire` ist das
Programm für ein echtes Windows - unter Wine ist DirectComposition ein Stub, dort läuft nur der Rückfall. GPU gegen Software darf höchstens 2 Farbstufen abweichen (gemessen 1).
