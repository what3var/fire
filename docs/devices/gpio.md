# GPIO (`#import "gpio"`)


Digital pins. It needs `time` (the clock of the time limits). The natives are C (`packages/gpio/native/fire_bridge_gpio.h` over `fire_gpio_*` of the platform files of the package, see `packages/gpio/native/fire_gpio_c.h`; the implementations are `packages/gpio/native/fire_gpio_*.h`): the **GPIO character device** of Linux
(`/dev/gpiochipN`, the v2 ioctl interface of kernel 5.10+ - Raspberry Pi and other boards; used only when the kernel headers are there, `FIRE_NO_GPIO` switches it off), **ESP-IDF `driver/gpio`** on an ESP32
(add the components `driver` and `esp_timer`), and a stub elsewhere (Windows, macOS: no chips). Every platform has the **simulated chip** `"sim"`, so a program can be written and tested on the PC.

```
#import "gpio"

var led = new Gpio.Pin(17).Output()                        // line 17 of the default chip, an output that starts low
led.Write(true)
led.Toggle()                                               // returns the new level

var button = new Gpio.Pin(27).Input(Gpio.Pull.Up, Gpio.Edge.Falling)
if (button.WaitEdge(5s) != Gpio.Edge.None) { print("pressed at " + button.EdgeTime + " us") }
button.OnEdge = (edge, micros) => { print("edge " + edge) }
button.Poll()                                              // hands every waiting edge to OnEdge; call it from the program's loop
```

* `Gpio.Board.Chips()` lists the chips (`"sim"` first, then `"gpiochip0"`, ... on Linux, `"gpio"` on an ESP32); `Gpio.Board.DefaultChip()` is the first real one, or `"sim"` if the machine has none (`new Gpio.Pin(line)`); `Gpio.Board.Available()` tells whether there is
  hardware. `new Gpio.Pin("gpiochip1", 4)` names the chip.
* A pin is configured by `Input(pull, edge)` (`Gpio.Pull.None/Up/Down`, `Gpio.Edge.None/Rising/Falling/Both`) or `Output(initial, drive, pull)`; both return the pin. `drive` is
  `Gpio.Drive.PushPull` (the default) or `Gpio.Drive.OpenDrain`: high lets go of the line, so that a pull resistor or another one on the line decides. Opening claims nothing, configuring does: a second pin on the same line throws `Gpio.BusyException`. `Close()` gives it back.
  `Read()` (bool) / `ReadInt()`, `Write(bool)`, `Toggle()`; an output can be read back.
* Edges are collected (by the sim, by the kernel's event queue, by an interrupt on the ESP32) and handed out one by one: `TakeEdge()` (no waiting; `Gpio.Edge.None` if there is none, else `Rising`/`Falling`), `WaitEdge(timeout)` (polls and sleeps 1 to 5 ms, so `terminate` and other threads
  work; `None` when the time ran out) and `Poll()`. `EdgeTime` is when the edge that was taken last happened (microseconds on a clock that only goes forward). At most 16 edges are kept per pin; when nobody takes them the oldest are lost (Linux: the kernel's queue).
  Nothing is debounced: a mechanical button needs a pause in the program.
* **The simulated chip** has the lines 0..31. `Gpio.Sim.Wire(a, b)` / `Unwire(a, b)` connect two lines (what one drives, the other sees; two outputs that disagree: low wins), `Gpio.Sim.Drive(line, level)` / `Release(line)` drive a line from outside like a button or sensor
  (`Gpio.Sim.Level(line)` looks at the level, `Gpio.Sim.Output(line)` what the program drives: 1/0, or -1 while the line is no output of it), pull resistors work on inputs, `Gpio.Sim.Reset()` removes wires and drives. Edges and busy-ness behave as on the real thing.
  Boards have resistors of their own: `Gpio.Sim.Pull(line, Gpio.Pull.Up, 10kOhm)` puts one at a line (`Gpio.Pull.None` takes it away), the pulls of the program have 45 kOhm. `Gpio.Sim.PullResistance(line, up)` is what pulls a line up
  or down now (undefined: nothing); the stronger one decides, as strong as each other is low. `Gpio.Sim.Floating(line)`: nothing drives or pulls the line, so its level means nothing - on a real board it would be chance.
  A circuit of the package `circuits` can sit on the lines (`Circuits.GpioLine`, [Circuits](../circuits/README.md)).
  **In spark** the simulated chip of a program that runs in the VM shows in the Devices panel as `gpio:sim` (the chip and the port of `GpioDriver` that stands for it
  are both called `sim`): the program reports the levels of the 32 lines whenever one changed - a pin opened, set or closed, a wire, a level driven from outside
  (`Gpio.SimLink`, `DeviceHost.Report`) -, each report is a packet of the packet trace ([spark](../tools/spark.md#devices-spark-in-fire)). A `Gpio.Port` on the simulated chip
  reports a write of several lines once. A native program is shown under the debugger only (else it has no connection to spark). Under the debugger these pins and the circuits of the project's
  [simulation](../tools/spark.md#the-pins-of-a-program) work together: an output drives a circuit, an input reads it, with an edge at the moment the circuit had it. `Gpio.Sim.Drive` and an output of the program win over a circuit.
* Errors are `Gpio.GpioException` (with a `Code`): `NotFoundException` (3: no such chip or line), `BusyException` (4), `PermissionException` (5: on Linux the user must be in the group `gpio`) and `UnsupportedException` (6).
  Bad use (reading a pin that is not set up, writing an input, taking edges of an output) is code 1.
* An output can be dimmed: [software PWM](#software-pwm) on every line.
* On the ESP8266 outputs have worked on a board (December 2026); inputs, pulls and edges have not been tried there. Not tried on hardware yet: the Linux and ESP32 backends, which are written against the documented interfaces, and the PWM on any of them; the ESP32 file compiles against a stand-in of `driver/gpio.h`, the Linux one against the kernel headers.

## Software PWM

`Pwm()` makes a line an output that switches so fast that only the share of the time it is high matters: the brightness of an LED, the speed of a fan. It works on
every line that can be an output, with any mix of frequencies, because the program makes the edges and not a unit of the chip. An LED that fades in and out:

```fire
#import "gpio"

var led = new Gpio.Pin("sim", 17).Pwm()                 // on a board: new Gpio.Pin(17).Pwm()
for (var round = 0; round < 2; round = round + 1) {
    for (var step = 0; step <= 255; step = step + 5) {
        led.Value = step                                // an int: a step of 0 to 255
        Sleep(10ms)
    }
    for (var share = 1.0; share > 0; share = share - 0.02) {
        led.Value = share                               // a float: the share itself
        Sleep(10ms)
    }
}
led.Value = 0
```

* **`Value` goes by the type of what it gets**: a `float` is the share (0.0 to 1.0), an `int` a step of the range (0 to 255, or what `Pwm(range: 100)` says), `true` and `false`
  are 100 % and 0. **So `Value = 1` is 1/255 and `Value = 1.0` is full on.** `Duty` is the share in any case (`Duty = 1` is full on) and can be read. What is outside is cut to the
  range; `NaN`, `undefined`, a value with a unit and anything else are an `ArgumentException`.
* A new value counts from the next period on, so no pulse is cut; 0 and 100 % are constant levels and cost nothing. `Pwm()` starts at 0. `Write(bool)` is 100 % or 0, `Read()` the level at this moment, `Toggle()` an error
  (code 1). `Input()`, `Output()` and `Close()` end the PWM, and the line is low first. `IsPwm` and `Range` tell what the pin is.
* **The frequency** that counts is the nearest one that is set: of the pin (`Pwm(50Hz)`, `led.Frequency = 50Hz`), of the chip (`Gpio.Pwm.SetFrequency("gpiochip0", 100Hz)`, `port.PwmFrequency` of a `Gpio.Port`) or of the
  program (`Gpio.Pwm.Frequency`, 200 Hz at the start). Setting one changes the running pins that depend on it, `undefined` takes it back. 1 Hz to 1000 Hz on Linux, to 5000 Hz on the ESP chips and
  the simulated one; outside an `ArgumentException`. `1kHz` and `1000Hz` are the same
  (the package brings the units of [`units.electrical`](../language/05-units.md#the-electrical-units) along).
* **What makes the edges**: on Linux one thread for all pins (with real-time priority where the user may have it); on the ESP8266 the hardware timer FRC1; on the ESP32 one `gptimer` of its own (the component `esp_driver_gptimer`;
  with `CONFIG_GPTIMER_ISR_IRAM_SAFE` - `CONFIG_GPTIMER_ISR_CACHE_SAFE` in newer versions - set also `CONFIG_GPTIMER_CTRL_FUNC_IN_IRAM`, else `Pwm()` is an `UnsupportedException`). A program without PWM has none of it.
* **Precision**: on Linux an edge is late by what the system needs to wake the thread, some ten microseconds and under load milliseconds. LEDs, fans and heaters do not mind; a servo can twitch. A step of 1/255 at 200 Hz is
  20 µs: a lower frequency makes small values even.
* **The end**: the lines go low when the program ends, also after an exception and (Linux) at Ctrl+C and `kill`, unless the program handles that signal itself. After `kill -9`, a crash or a power cut they stay as they were: a heater
  or a motor needs a protection of its own.
* **The simulated chip** has no thread: level and edges are computed from the clock when the program looks, so the times of the edges are exact. `Gpio.Sim.Duty(line)` and `Gpio.Sim.Frequency(line)` say what the program set, also through a wire
  (`undefined`: no PWM on the line) - a test does not have to measure. In spark the Devices panel shows the duty behind the box of the line; the program reports it when it changes, not every edge.

## On the PC: the simulated chip

```fire
#import "gpio"

Gpio.Sim.Wire(4, 5)                                     // two lines of the simulated chip, connected
var led = new Gpio.Pin("sim", 4).Output()
var sense = new Gpio.Pin("sim", 5).Input(Gpio.Pull.None, Gpio.Edge.Both)
led.Write(true)
print(sense.Read())                                     // True
print(sense.TakeEdge() == Gpio.Edge.Rising)             // True
led.Toggle()
print(sense.Read())                                     // False

var button = new Gpio.Pin("sim", 7).Input(Gpio.Pull.Up, Gpio.Edge.Falling)
Gpio.Sim.Drive(7, false)                                // someone presses the button
print(button.WaitEdge(1s) == Gpio.Edge.Falling)         // True
```

* **ESP8266** ([target](../targets/esp8266.md)): `"gpio"` as on the ESP32; GPIO 6-11 (flash) are refused, GPIO 16 has only the pull-down and no edges. The interrupt only stores the time of the edge. Outputs have worked on a board (the owner, December 2026), the rest is compiled against the ESP8266_RTOS_SDK.
