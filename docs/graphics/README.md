# Graphics 2D: framebuffers, renderers, windows

Drawing in fire happens in a **framebuffer** - a picture in memory. A **renderer** draws into it with **brushes** (areas) and **pens** (lines), a
**window** shows it. The three are separate: a framebuffer can live without a window (a picture to save, a display on a board), several renderers can
draw into one framebuffer, and one framebuffer can be shown by a window.

| Import | Brings |
| --- | --- |
| `#import "graphics"` | `Framebuffer`, `Renderer`, `SolidBrush`, `Pen`, `Fonts`, `Slicer` - no window, works everywhere (also on a board) |
| `#import "windows"` | `Window`, `WindowManager`, `EventType`, `Clipboard`, `SystemTheme`, `Backdrop`; brings `graphics` with it |
| `#import "ui"` | the [user interface library](../ui/README.md), on top of both |

![Shapes, a translucent brush and text in two fonts](../images/graphics-shapes.png)

```fire
#import "windows"

var fb = new Framebuffer(480, 270)
var win = new Window(fb, "Graphics")
var r = new Renderer(fb)

r.ClearTo(0xFF2B1E10)                                        // opaque dark blue (0xAABBGGRR)
r.FillRect(20, 20, 200, 120, new SolidBrush(0xFFE08020))
r.FillCircle(330, 90, 60, new SolidBrush(0xFF40C060))
r.FillTriangle(60, 250, 140, 160, 220, 250, new SolidBrush(0xFF20B0E0))
r.DrawLine(240, 160, 460, 250, new Pen(0xFFFFFFFF, 3))
r.DrawEllipse(380, 200, 70, 40, new Pen(0xFF8080FF))
r.FillRoundRect(250, 180, 100, 60, 12, new SolidBrush(0xFFC060C0))
r.FillRect(150, 80, 250, 90, new SolidBrush(0x80FFFFFF))     // translucent: blends with what is below

var ink = new SolidBrush(0xFFFFFFFF)
r.DrawText(24, 24, "console font (8x14)", ink)
r.DrawText(24, 44, "the small bitmap font", ink, undefined, Fonts.Get("8x8"))
r.DrawText(160, 108, "Hello, fire!", new SolidBrush(0xFF000000), undefined, Fonts.Get("DejaVu Sans"), 28)

while (win.Tick()) { }                                       // show it until the window is closed
```

## Colours

A colour is an `int[32]`. **0 to 255 is an index into the framebuffer's palette**, any other number a direct colour `r + g*256 + b*65536 + a*16777216`
(written in hex: `0xAABBGGRR`; alpha 255 = opaque, 0 = invisible). So `0xFF0000FF` is opaque red, and `0` is palette entry 0 (black), not "transparent".
`UI.Color.Rgb(r, g, b)` (with `ui`) builds an opaque colour.
So `0`, `new SolidBrush(0)` and `SetPixel(x, y, 0)` are opaque black (palette entry 0 of the default palette), while a direct colour written without
an alpha byte - `0x336699`, any number above 255 below `0x01000000` - has alpha 0 and is transparent (with blending nothing is drawn, `ClearTo` writes transparent pixels): an opaque colour needs alpha `0xFF` (`0xFF996633` is
r 0x33, g 0x66, b 0x99; the theme's `0xRRGGBB` values such as `SetColors(dark, accent)` and markup's `#RRGGBB` are converted for you), and fully
transparent is the smallest number that is no palette index with alpha 0, `0x00000100` - which is why `UI.Color.Transparent()` is `256`.

A colour has 32 bits in every program, whatever the width of `int` (`#intwidth`). An opaque one is therefore a negative number when it is printed
(`0xFF0000FF` is `-16776961`), as `GetPixel` always gave it. A hex literal goes in as its [bits](../language/03-operators.md); a number of the type `int` needs
a declaration or a cast:

```
int[32] dark = 0xFF202020                       // a colour of your own: declare int[32]
int[32] marks[] = [0xFF0000FF, 0xFF00FF00]
brush.Color = dark
brush.Color = (r + g * 256 + b * 65536 + 0xFF000000)$int[32]   // calculated in int: $int[32] takes the low 32 bits
print(brush.Color == 0xFF202020)                // True
print((brush.Color >> 24) & 255)                // 255, the alpha (or: brush.Color >>> 24)
print(brush.Color & 0xFFFFFFFF)                 // 4280295456, as a number without a sign (an int of 64 bits)
```

`int c = 0xFF202020; brush.Color = c` is an error (`TC001`): `c` holds the number 4280295456, which no `int[32]` holds. The message names the way out: declare `int[32] c`, or write `c$int[32]`, which takes its bits (`c!int[32]` throws for it).
Where the value comes through an `any` (a binding, a setting) the number has to fit: 4280295456 is an `OverflowException` there; where a member is set by its name (a style,
a trigger, a binding found at run time) its message names the property.

The default palette is in the style of xterm-256: 0-15 the 16 classic CGA colours, 16-231 a 6x6x6 colour cube, 232-255 a grey ramp. It can be
changed: `fb.SetPaletteColor(index, color)`, `SetPaletteRgb(index, r, g, b)`, `GetPaletteColor(index)`, `ReadPalette(withAlpha)` / `WritePalette(data)`.

## Framebuffer

| Member | Meaning |
| --- | --- |
| `new Framebuffer(width, height, mode = ColorMode.Rgba)` | a new picture; `ColorMode.Palette`: one byte per pixel, an index into the palette (changing a palette entry recolours every pixel with that index - palette animation) |
| `Framebuffer.FromFile(path)`, `FromImage(data)`, `FromResource(resource)` | a picture from a PNG, BMP or GIF (the format is recognised by its first bytes; GIF: the first frame). An indexed picture becomes a palette framebuffer with the file's palette, everything else RGBA; a `mode` forces one: `FromFile(path, ColorMode.Palette)` |
| `Framebuffer.FromPixels(width, height, bytes, mode = ColorMode.Rgba, palette)` | from raw pixels (RGBA: 4 bytes per pixel, palette: 1) |
| `Width()`, `Height()`, `Mode()`, `Resize(w, h)` | size and mode |
| `Afterglow(fresh, keep)` | the afterglow of a screen: every channel of a pixel becomes the larger of its old value times `keep` (0-1) and its value in the framebuffer `fresh` - a light that shall fall to 1/8 within X seconds: `keep = Math.Exp(-Math.Log(8) * elapsed / X)` |
| `ToPng()` | the picture as the bytes of a PNG file - `IO.File.WriteAllBytes("x.png", fb.ToPng())` ([files](../stdlib/filesystem.md)) |
| `ReadBytes()`, `WriteBytes(data)`, `ReadByte(offset)`, `WriteByte(i, v)`, `ByteCount()` | raw access, row by row from the top |
| `Tinted(color)` | a NEW framebuffer, every channel multiplied by `color` (alpha too): a white icon becomes `color` and keeps its transparency, black stays black; a palette picture keeps its indices and gets a tinted palette. It goes over every pixel - make it when the colour changes and keep it (e.g. an icon in the [accent's text colour](../ui/windows.md)) |
| `ToMask(threshold, darkIsRemoved, alphaThreshold)` | a black/white mask (for the [slicer](#slicer-pictures-to-tool-paths)) |
| `TransparentIndex` | the transparent palette index of a loaded picture (-1: none) |
| `Accelerated` | true when the framebuffer lives on the GPU (below) |

**Enums and ints.** Every member that takes a `ColorMode`, `BlitMode`, `PenShape`, `PathKind` or `FillStrategy` takes it as the enum and, as an overload
of the same name, as its number (`new Framebuffer(w, h, 1)` is `new Framebuffer(w, h, ColorMode.Palette)`; the loaders also take -1: like the file) - an enum
is a type of its own for overloading ([SPEC 5.4.3](../spec/SPEC.md#543-overloading-by-parameter-type)).

Errors are a `GraphicsException`; a picture that cannot be read is an `ImageException`. `FromFile` reads only what the host allows (in spark and
`forge` everything, an embedding host can restrict it).

## Renderer

`new Renderer(framebuffer)` draws into one framebuffer. Areas take a **brush**, lines and outlines a **pen**:

| Group | Methods |
| --- | --- |
| clear | `Clear()`, `ClearTo(color)` |
| pixels | `SetPixel(x, y, color)`, `GetPixel(x, y)`, `GetPixelIndex(x, y)` |
| areas (brush) | `FillRect`, `Fill(brush)` (everything), `FillCircle(cx, cy, r, brush)`, `FillEllipse(cx, cy, rx, ry, brush)`, `FillTriangle`, `FillPolygon(points, brush)`, `FloodFill(x, y, brush)`, `FloodFillBorder(x, y, brush, border)`, `FillRoundRect(x, y, w, h, radius, brush)` |
| lines (pen) | `DrawPoint`, `DrawLine(x0, y0, x1, y1, pen)`, `DrawPath(points, pen, closed)`, `DrawRect`, `DrawCircle`, `DrawEllipse`, `DrawTriangle`, `DrawPolygon(points, pen, closed)`, `DrawRoundRect(x, y, w, h, radius, pen)` |
| text | `DrawText(x, y, text, foreground, background, font, size)`, `TextWidth(text, font, size)`, `TextHeight(font, size)`, `TextAscent(font, size)` - see [fonts](fonts.md) |
| pictures | `Blit(source, x, y, mode, key)`, `BlitRegion(source, sx, sy, sw, sh, dx, dy, mode, key)`, `BlitScaled(source, sx, sy, sw, sh, dx, dy, dw, dh, mode, key)` with a `BlitMode` (`BlitMode.Copy` the default; or its number) (a negative width or height mirrors) |
| effects | `DrawShadow`, `Blur`, `DrawMaterial` (below) |
| clipping | `SetClip(x, y, w, h)`, `ResetClip()` - every drawing call stays inside |
| a text console | `Print(text)`, `Locate(row, column)`, `SetColor(foreground, background)`, `CellWidth()`, `CellHeight()` - the framebuffer as a text screen with the console font |

`points` is a flat array `[x0, y0, x1, y1, ...]`; polygons are filled with the even-odd rule. `BlitMode`: `Copy` (everything), `Transparent` (leave out
transparent source pixels - alpha 0, or the colour key / transparent index of a palette picture), `Blend` (mix by alpha).

**Brushes and pens:** `new SolidBrush(color)` (`Color` can be changed), `new Pen(color, width = 1, shape = PenShape.Round)` (`Color`, `Width` 1..512,
`Shape`: `Round` or `Square`). A translucent pen blends the whole line once (overlaps are not blended twice). A brush or a pen is destroyed with its owner (a local
of a method goes at its end) and its slot in the table of the library is used again - drawing code may make one for every call; the `Id` of a destroyed brush or pen
never becomes valid for another one (it carries a counter of how often its slot was used), so a number kept longer than its object only fails.

### What stays of a framebuffer or a renderer that is destroyed: one slot

A `Framebuffer`, a `Renderer` and a font are numbers (`Id`) into tables of the graphics bridge (`fire_bridge_graphics.h`: `FireGfxTables`). Destroying one frees what it
holds - the pixels (and the twin on the GPU), the renderer with its reference to the target, a loaded font - and leaves **its slot**: one pointer (8 bytes on a 64-bit
target, 4 on a 32-bit one) in the table of the framebuffers and one in that of the renderers. The tables **never reuse a slot of a framebuffer, a renderer or a font** (unlike
brushes and pens, see above), they only grow, by doubling their capacity. A slot costs 8 bytes in each table (400,000 renderers or framebuffers made and destroyed: +3.1 MB; the same number of brushes: +0). Measured with 2000 opens and closes each (VM and
native alike, 64 bit; `Framebuffer.Id` of a new one after the rounds minus the one before):

| What is opened and closed | Ids of framebuffers taken | Slots kept | Memory after the warm-up |
| --- | --- | --- | --- |
| a popup that is a plain element (`ShowPopup`/`ClosePopup`) | 0 | none | 0 |
| a context menu or the menu of a menu bar (`ShowMenu`, `MenuBar.Open`) | 1 per open (the kept surface of the popup, with its renderer) | 8 + 8 bytes | 16 bytes per open |
| a dialog window (`UI.DialogWindow`, 640 x 480: 1.2 MB of pixels) | 2 per dialog | 2 framebuffer slots and the renderer slots of its root: 16 to 32 bytes | 12 to 16 bytes per dialog measured (8000 dialogs: +16 KB per 1000 after the warm-up) - the 1.2 MB of pixels are freed (2.4 GB would be left after 2000 dialogs otherwise) |
| a frame | 0 | none | 0 |

So the cost is **a few dozen bytes for each popup, menu or dialog that is opened - never for a frame**, and nothing but the table slot: the pixel buffers, the renderers and
the native handles are freed with their objects (`fire_gfx_fbRelease`, `fire_gfx_rendererDelete`). A window that is used all day grows by about 16 bytes for each menu opened:
**a megabyte is reached after about 65,000 menus** (about 32,000 dialogs - 2 framebuffers each), because the capacity of a table doubles (the real use is at most twice the
slots). A program that opens a surface in a loop of its own (an image for every frame) is different: `Framebuffer.Id` goes up with each `new Framebuffer`, so keep and
reuse such a picture (`Resize`) instead of making a new one.

**Why there is no pool yet:** a slot can be given again only when an id that was kept longer than its object cannot reach the next object in it. Brushes and pens have that
(the high bits of the id count how often the slot was used, `FireGfxIdPool`); the framebuffer, renderer and font ids are plain indices, and several places read them as
such: `fire_gfxb_fbOf`/`fire_gfxb_rendererOf` and the direct `t->framebuffers[id]`/`t->renderers[id]` of `fire_bridge_graphics.h` (also `Framebuffer.Destroy`,
`Slice`, `RndCreate`, the presenter hooks), `native/abi/fire_gfx_host.h` (the host of the VM and the editor: `fire_gfx_host_reset` empties the tables at the end of a program,
and the host finds a framebuffer by its number to show it), the scene3d bridge (`fire_bridge_scene3d.h`, DirectDrawing reads `t->framebuffers[fb.i]`), the windows bridge
(a window holds the id of the framebuffer it shows) and `libforge.c`, which includes the host header. All of them would have to carry the generation counter, and a window
that shows a framebuffer by number would show another one if a destroyed id were given again. The ROADMAP ("Id tables of framebuffers, renderers and fonts: a free list and
a generation counter") has it as a last item; it becomes worth doing when a program is meant to run for months and open surfaces without a pause (a kiosk), not before.

**Alpha blending** (`renderer.AlphaBlending`, on by default) mixes translucent colours with what is below - in an RGBA framebuffer. In a palette
framebuffer an alpha from 128 is opaque, below it nothing is drawn. `Clear` and `ClearTo` always set the pixels as they are.

**Scale:** `renderer.Scale` (1.0) draws everything larger - the UI uses it for the display scaling; coordinates stay logical.

### Rounded shapes, shadows and materials

The modern look of the UI is drawn by these calls, which any program can use:

| Call | Meaning |
| --- | --- |
| `FillRoundRect(x, y, w, h, radius, brush)`, `DrawRoundRect(x, y, w, h, radius, pen)` | rounded rectangles, anti-aliased corners |
| `DrawShadow(x, y, w, h, radius, softness, color, offsetY)` | a soft shadow around a rectangle |
| `Blur(x, y, w, h, radius, cornerRadius)` | blurs an area of the framebuffer |
| `DrawMaterial(kind, x, y, w, h, radius, tint, baseColor, options)` | `MaterialKind.Tint`, `Glass` or `Acrylic`: blur, tint and noise like the materials of Windows 11; `options` from `MaterialOptions.Blur`, `Transparency`, `Dark` |

### On the GPU

Where a GPU with Vulkan is there, an RGBA framebuffer can live on it: shapes, text, blits, shadows, blur and materials are then drawn by the GPU, and
the pixels come back only when something reads them (`GetPixel`, `ToPng`) - a window shows the GPU's picture directly. `FIRE_GFX_GPU=1` in the
environment puts every RGBA framebuffer there; `fb.Accelerated` tells whether it worked, `Framebuffer.GpuError()` why not. Without a GPU, for palette
framebuffers and on boards, the software renderer draws the same picture.

## Windows

```fire
#import "windows"

var fb = new Framebuffer(320, 200)
var win = new Window(fb, "Events")
var r = new Renderer(fb)
var dot = new SolidBrush(0xFF0080FF)
r.ClearTo(0xFFFFFFFF)
win.EnableEvents()
while (win.Tick()) {                       // shows the frame, fetches the events; false when closed
    any e = win.NextEvent()
    while (e != undefined) {
        if (e[0] == EventType.MouseDown) { r.FillCircle(e[2]!int, e[3]!int, 6, dot) }
        if (e[0] == EventType.KeyDown) { print("key " + e[1]) }
        e = win.NextEvent()
    }
}
```

| Member | Meaning |
| --- | --- |
| `new Window(framebuffer, title, manager = WindowManager.Default)` | a window that shows the framebuffer (it is not owned by the window - keep it) |
| `Tick()` | one cycle: show the frame, collect the events; `false` once the window is closed (waits for the display's refresh with `VSync`, on by default) |
| `Show(modal)`, `Run()` | on the window manager (below) |
| `Close()`, `IsClosed`, `AutoClose` | closing; with `AutoClose = false` a click on the close button only reports `CloseRequest` and the program decides |
| `AutoResize` | `AutoResizeMode`: `None` (default) the picture is stretched; `Trivial` the framebuffer follows the window's size (when the user resizes it); `Fluent` the same, and the program keeps drawing while the edge is dragged, where the desktop allows (Windows, see the layer spec) |
| `SetSize(width, height)`, `Scale` | the window's size; the display scale |
| `Resizable`, `MinWidth`, `MinHeight`, `MaxWidth`, `MaxHeight` | what the user may do with the size: `Resizable` (default true) false takes away the sizing border and the maximize button; the smallest and the largest size of the content in pixels as `SetSize` takes it (0, the default: no limit; the smallest wins where they contradict). `SetSize` stays inside them, a window that is outside new limits is brought inside (a resize event follows); settable before the window is shown and while it is open, reading gives the last value. Not supported in the browser (the values are kept, `SetSize` is clamped) |
| `Cursor` | the mouse pointer (0 arrow, 1 text, 2 wait, 3 cross, 4 progress, 5-9 sizes and move, 10 not allowed, 11 hand) |
| `Backdrop` | what the desktop shows behind the window: `Backdrop.None`, `Transparent`, `Blur`, `Acrylic`, `Mica` (what was given) |
| `Dark` | the frame and title bar of the desktop - and the material behind the window - dark (`true`) or light (`false`); `undefined` (the default): as the system is. A `UI.Root` says it for its window ([dark mode](../ui/windows.md#the-look-of-the-system)) |
| `ClickThrough` | false; `true`: clicks and the pointer go through the transparent pixels (alpha 0) to the windows below - a figure on the desktop with `Backdrop.Transparent` |
| `Fullscreen`, `IsFullscreen` | the whole screen without a frame, and the state (see [windows](../ui/windows.md)) |
| `VSync` | true: `Tick()` waits for the refresh of the display; false: it returns at once |
| `Frameless`, `TopMost` | without the frame and title bar of the desktop; above the other windows (Wayland: no frame, but the compositor decides what is on top) |
| `ShowInTaskbar` | true; false: no button in the task bar and not in Alt+Tab (Windows: a tool window; X11: skip taskbar and pager; macOS: the program becomes an accessory without a Dock icon; Wayland: the compositor decides) |
| `Activate()`, `IsActive`, `ActivateOnShow` | `Activate()` brings the window forward and gives it the keyboard (Windows `SetForegroundWindow`, X11 `_NET_ACTIVE_WINDOW`; Wayland and macOS: the desktop decides); `IsActive` is live (those two: what was asked for); `ActivateOnShow` (true) activates a window when it opens; a closing modal window hands the activation to its `Owner` - [Focus and activation](../ui/windows.md#focus-and-activation) |
| `SetIcon(icon)` | the picture of the window in the task bar, the title bar and Alt+Tab - a copy of the pixels with their alpha (32 x 32 or 64 x 64; `undefined`: the program's own again). macOS shows the bundle's, Wayland the one of the .desktop file |
| `Position()` | where the window is: its top left corner `[x, y]` on the screen, also after the user moved it (`-1` while not known; from the first call on a managed window says it with every cycle). Wayland does not say |
| `SetPosition(x, y)`, `WorkArea()` | the top left corner on the screen; the desktop without its panels and task bars, `[x, y, width, height]` (`-1` while not known: a window on a manager's thread answers after a cycle). Screen pixels (macOS: points). Wayland places windows itself and says nothing |
| `BeginMove()` | in a MouseDown: the desktop moves the window with the mouse until the button is let go - the title bar of a frameless window |
| `PresentArea(x, y, width, height)` | show only this area at the next tick (the UI uses it) |
| `Rest(ms)` | in `OnCycle`: nothing is to be done for now, the loop of the manager may wait up to `ms` before the next cycle; an event ends the wait ([A window at rest](../ui/windows.md#a-window-at-rest)) |
| `PresentsShown`, `PresentsUnchanged`, `LastPresented()` | what the cycles of a managed window handed over to the display: the number of cycles that handed over a frame (the area named by `PresentArea`, else the whole frame), the number whose area was empty (nothing new), and the last area as `[x, y, w, h]` (`[0, 0, -1, -1]`: no area named, the whole frame; zeros before the first). A program that traces its window uses them to tell "nothing was painted" from "nothing was shown" |
| `TouchMouse` | touches also arrive as mouse events (default on) |
| `SetTextInputArea(x, y, width, height)` | where the input method (IME) shows its candidates |
| `StartDrag(text, files)`, `CanStartDrag()` | drag text or files into another program |

### Events

`EnableEvents()` switches a queue on; after every tick `NextEvent()` returns one event after the other (`undefined` when none is left). The event is an
array - `e[0]` is the `EventType`, the rest depends on it; positions are pixels of the framebuffer:

| Event | Array |
| --- | --- |
| `MouseDown`, `MouseUp` | `[type, button, x, y]` |
| `MouseMove` | `[type, x, y, buttons]` |
| `MouseMoveRelative` | `[type, dx, dy, buttons]` - how far the mouse moved since the last one |
| `MouseScroll` | `[type, scrollX, scrollY, x, y]` |
| `KeyDown`, `KeyUp` | `[type, keycode, scancode, modifiers, repeated]` |
| `TextInput` | `[type, text]` (typed text, after the keyboard layout) |
| `TextEditing` | `[type, text, cursor, marked]` (an input method composing) |
| `Resize` | `[type, width, height]` |
| `Close`, `CloseRequest`, `MouseEnter`, `MouseLeave`, `FocusGained`, `FocusLost` | `[type]` |
| `ScaleChanged` | `[type, scale]` |
| `TouchDown`, `TouchMove`, `TouchUp` | `[type, finger, x, y, pressure]` |
| `JoystickAxis` | `[type, joystick, axis, position]` (-1 to 1) |
| `JoystickButtonDown`, `JoystickButtonUp` | `[type, joystick, button]` |
| `JoystickHat` | `[type, joystick, hat, directions]` (bits: 1 up, 2 right, 4 down, 8 left) |
| `JoystickAdded`, `JoystickRemoved` | `[type, joystick]` |
| `DropFiles`, `DropText` | `[type, paths, x, y]`, `[type, text, x, y]` - dropped from another program |
| `DragHover`, `DragLeave` | `[type, x, y]`, `[type]` - something is dragged over the window |

There are also callbacks (`RegisterMouseDown(func (int b, float x, float y) => ...)`, `RegisterKeyDown`, ... one per event type). They run during the cycle
that delivers the event (`win.Tick()`, `Run`, `Show(true)`, or the cycle a started manager asks for at a safe point), with the program's real variables.

An exception that leaves a callback goes to the call that ran the cycle, once the cycle is done: `try { win.Tick() } catch (e) { ... }` catches it, the other
callbacks of that cycle do not run, and `Run`/`Show(true)` end with it (the manager is ready for the next `Run`). Without a `try` the program ends, like with
any unhandled exception. A cycle that runs at a safe point (a started manager, `Show()`) has no caller to go to: the exception is printed on the error output
and the program goes on. See [SPEC 8.1.4](../spec/SPEC.md#814-native-callbacks).

### Windows and the window manager

Windows run on a **window manager** that shows their frames and collects their events. `WindowManager.Default` is the one every window uses unless
it is given another.

| Call | Meaning |
| --- | --- |
| `win.Tick()` in a loop of your own | one cycle of this window |
| `win.Run()` / `manager.Run()` | the manager's loop on this thread until its windows are closed; `win.OnCycle` (a lambda) runs in every cycle |
| `win.Show()` | shows the window and goes on: the manager gets a thread of its own, the program handles events at its safe points and waits at its end until the window is closed |
| `win.Show(true)` | modal: returns when the window is closed; the manager's other windows take no input meanwhile (`IsBlocked`) |

On macOS windows may only live on the main thread: there the manager's thread only gives the beat and the program shows the windows at its safe points.

## Clipboard

`Clipboard` (with `windows`) is the clipboard of the desktop:

| Member | Meaning |
| --- | --- |
| `GetText()`, `SetText(text)`, `HasText` | text |
| `GetImage()`, `SetImage(fb)`, `HasImage` | a picture |
| `GetFiles()`, `SetFiles(paths)`, `HasFiles` | files (for a file manager) |

It holds one thing at a time. Without a desktop (a board, a test) the program has a clipboard of its own.

## The registry of the user (Windows)

`UserRegistry` (with `windows`) reads and writes texts below `HKEY_CURRENT_USER`, for example to register the file types of a program (`Software\Classes`): `Available`
(false where there is no registry - then `GetValue` gives `undefined` and every change `false`), `GetValue(key, name = "")`, `SetValue(key, name, value)`,
`DeleteValue(key, name = "")`, `DeleteKey(key)` (with everything below it). A key is a path with backslashes, the name `""` is the default value of the key.

## The system theme

`SystemTheme.Current()` tells the look of the desktop: `Scale`, `Dark`, `Accent` (`0xRRGGBB`), `Font`, `FontSize`, `Transparency`, `Embedded` (a
board without a desktop). The UI uses it; details in [windows and appearance](../ui/windows.md#the-look-of-the-system).

## Slicer: pictures to tool paths

`Slicer` turns a black/white mask into tool paths in millimetres - for a laser, a plotter or a CNC mill:

```fire
#import "graphics"

var picture = new Framebuffer(100, 100)
var r = new Renderer(picture)
r.ClearTo(0xFFFFFFFF)
r.FillCircle(50, 50, 30, new SolidBrush(0xFF000000))
var mask = picture.ToMask()                    // dark pixels become the area to work
var slicer = new Slicer(0.4, 25.4 / 100)       // line width 0.4 mm, a pixel is 1/100 inch
var zigzag = new Slicer(0.4, 25.4 / 100, FillStrategy.ZigZag)   // the strategy (default Contour; or ZigZag, OutlineOnly)
var paths = slicer.Slice(mask)
print(paths.Count > 0)                         // True
var first = paths[0]
print(first.Kind == PathKind.Outline || first.Kind == PathKind.Fill)   // True
```

`Slicer(lineWidth, pixelSize, strategy = FillStrategy.Contour)` with `Strategy` (a `FillStrategy`; the constructor also takes it as its number 0, 1, 2 and converts it), `FlipY` (true: Y points up, like machine coordinates) and `StepOver` (read: the distance of neighbouring paths, half the line width). Each
`ToolPath` has `Kind` (an int that compares with `PathKind.Fill` or `Outline`; `new ToolPath(PathKind.Outline, closed, points)` makes one), `Closed`, `Count()` (the points), `X(index)`, `Y(index)`.

## See also

* [Fonts](fonts.md) - bitmap and TrueType/OpenType text: hinting, gamma-correct and LCD anti-aliasing, kerning and shaping, bidi, fallback fonts
* [Resources](../stdlib/resources.md) - pictures and fonts inside the program
* [3D scenes](3d.md)
* For contributors: [the graphics layer](../spec/GRAPHICS_LAYER.md), [the display layer](../spec/UI_PLATFORM.md)
