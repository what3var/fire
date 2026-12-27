# Programs in a view (`#import "ui.host"`)

The standard library `ui.host` (package `fire-ui.host`, project `packages/ui.host`) shows a fire program that runs in a **process of its own** inside an
interface: the preview of spark, extensions that run apart from it. The program's windows are not windows of the desktop but a file that both processes
map - the display of `FIRE_DISPLAY_SHM` ([VM in C](../spec/VM_C.md), "Programme im Fenster der IDE"; the program's side is
`native/abi/fire_gfx_host.h`): the program writes its pictures and its mouse pointer into it, the host writes the events for it into a ring in it. No pipe
and no lock between the two: a sequence number that is odd while a picture is written. A program that crashes ends its view, not the host.

```fire
#import "ui.host"

var fb = new Framebuffer(800, 600)
var win = new Window(fb, "Preview")
var ui = new UI.Root(fb, win)
var view = new UI.Host.HostView()
view.Program = "examples/clock.fire"
view.OnMessage = (line) => print("the program says: " + line)
view.OnExited = (code) => print("it ended with " + code)
ui.Add(view)
ui.Run()
```

## `UI.Host.HostView`

| Member | Meaning |
|---|---|
| `Program`, `Arguments`, `WorkingDirectory` | what runs: a `.fire` file or a project with `forge run`, a program file `.fbc` with `fire run` (the `forge`/`fire` next to this program, `FIRE_FORGE`/`FIRE_VM`, else from `PATH`) |
| `Sandbox` | a [sandbox policy](../spec/SANDBOX.md) for the program (`""` none; `design`, `all`, `+file-write`, ...): the variable `FIRE_SANDBOX` of the program - its natives with effects throw a `SandboxException` |
| `Executable` | another program to start instead (it gets `Program` and the arguments as they are) |
| `AutoStart` | start when the view is first polled (default true) |
| `Start()`, `Stop(wait = 2000)`, `Restart()` | stop: the window is closed (the program's loop ends), a program that does not end within `wait` (`5s`, a `TimeSpan` or milliseconds) is ended |
| `IsRunning`, `HasExited`, `ExitCode`, `LastError` | its state |
| `OnMessage(line)`, `Messages` | what the program prints, line by line (its stdout and stderr, `FIRE_STDOUT_LINES=1`) |
| `OnExited(code)` | its end |
| `Picture`, `HasPicture`, `Display` | the last picture (a `Framebuffer`, pixels of the screen), the display file |
| `Scale`, `PictureWidth`, `PictureHeight`, `ToProgram(v)`, `ToView(v)` | the scale the program draws at, the picture in logical pixels, the conversions ([Scaling](#scaling)) |
| `Pump()`, `WaitForFrame(timeout, after)` | take what the program did (the root does it before every update); wait for a new picture (at most `timeout`, likewise; 5 s) |

The view gives the program its size (a `Resize` event when the view's size changes - the program's framebuffer follows with `AutoResize` - `Trivial` or `Fluent`), the mouse
(buttons, moves, the wheel, in pixels of the picture), the keys and typed text while it has the focus (Tab too), and shows the pointer the program wants.

### Scaling

The program draws at the **scale of the root** that shows the view (`UI.Root.Scaling`, 1.5 = 150 %): it gets it in the variable `FIRE_SCALE`
([SystemTheme](windows.md#the-look-of-the-system)), so its framebuffer has the pixels of the screen and the view shows the picture **one to one** - sharp,
the same size as the view's own interface. The size it is given and the mouse positions are pixels of the program (the view's logical pixels times the
scale; the program's root turns them back into the same logical ones), and what a program reports about its elements (`Ax`, `ActualWidth`, ...) is in
logical pixels like the view itself. `view.Scale` is the scale (1.0 until the view was polled or drawn), `PictureWidth`/`PictureHeight` the picture in
logical pixels, `ToProgram(v)`/`ToView(v)` convert. A program started before the view knew the scale takes its own system's.

## `UI.Host.DisplayFile`

The file a host and its program share for the picture. `UI.Host.DisplayFile.Create(folder = "", slots = 1024, capacity = 3840 x 2160 x 4)`
makes the file (in `/dev/shm` where there is one, else in the temporary folder; on Windows a file that goes with its last handle), `Path` is what the program
gets in `FIRE_DISPLAY_SHM`. `TakeFrame(fb)` copies the newest picture into a framebuffer (true when there was one not taken yet; its size follows the picture),
`Post(...)` and `MouseDown`, `MouseUp`, `MouseMove`, `Wheel`, `Key`, `Text`, `Resize`, `CloseWindow` write events (false when the ring is full);
`Cursor`, `ProgramPid`, `DroppedFrames`, `EventsTaken`, `FrameNumber` read the header; `Close()` unmaps and removes the file.

fire has no shared memory of its own: the natives of the package (`packages/ui.host/native/fire_bridge_host.h`, C) map the file - `mmap` on POSIX,
`CreateFileMapping`/`MapViewOfFile` on Windows - and copy the picture into a byte buffer of the program; where there is none (boards, the browser)
`DisplayFile.IsSupported` is false.

In markup (the root binds `namespace:host="UI.Host"`): `<host:HostView Program="child.fire" AutoStart="false" OnExited="Done"/>` ([Markup](markup.md)).

Tests: `forge test packages/ui.host/ui.host.fireproj` (VM; natively with `FIRE_FORGE` naming the forge that runs the child) - the file by itself (its header,
the ring that fills up, removed with Close), and a small program with a button started by `forge run` with `FIRE_DISPLAY_SHM`: its picture arrives and is
shown by the root, a click on the button reaches it (it prints `clicked`), closing its window ends it with 0.
