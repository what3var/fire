# Devices (`#import "devices"`)

The device framework is written in fire. Every device is a `Device`, and every device comes from a `Driver`. `DeviceManager` holds the drivers of the program and
finds their devices by identifier. The serial port of a printer, the GPIO port of a board, an I2C sensor and an SPI display all work the same way: `Read()`,
`Write(data)`, `Connect()`/`Disconnect()`. On top of these come text (`ReadString`, `WriteString`), commands (`DoCommand`) and waiting for data (`WaitFor`,
`WaitForString`).

The buses have pages of their own: [GPIO](gpio.md), [I2C](i2c.md), [SPI](spi.md), [USB](usb.md); serial ports and the loopback device come with
`devices` itself. In spark the **Devices** panel shows the devices and traces their packets.

```fire
#import "devices"
#import "gpio"
#import "i2c"

DeviceManager.AddDriver(new SerialDriver())     // serial ports + the loopback device "loopback:echo"
DeviceManager.AddDriver(new GpioDriver())       // GPIO ports: gpio:gpioa, gpio:gpiob, ... and gpio:sim
DeviceManager.AddDriver(new I2cDriver())        // I2C buses: i2c:i2c-1, ..., i2c:sim

foreach (d in DeviceManager.Devices()) { print(d.Identifier()) }

var port = DeviceManager.Get("gpio:sim")        // on a board: "gpio:gpioa"; a bare name ("gpioa") works when only one driver has it
port.Write(0b1010)                              // lines 1 and 3 high, the others low (all as outputs)
print(port.Read())                              // 10

I2c.Sim.Add(0x48)                               // a simulated sensor; on a board: "i2c:i2c-1/0x48"
I2c.Sim.SetRegister(0x48, 0, 21)
var sensor = DeviceManager.Get("i2c:sim/0x48")!I2c.Target   // a device at an address of a bus
print(sensor.ReadRegister(0))                   // 21
```

## Devices

| | |
|---|---|
| `Identifier()` | `driver:name` (`serial:COM3`, `gpio:gpioa`, `i2c:i2c-1/0x48`, `spi:spidev0.0`) |
| `Name` | the name within the driver |
| `Read()` / `Write(data)` | the raw data: a byte buffer, or the levels of a GPIO port as an `int`. If the device cannot do it, it throws `NotSupportedException` |
| `ReadString()` / `WriteString(text)` | text, one character per byte (Latin1) |
| `DoCommand(command)` / `DoCommands(list)` | a text goes out as a line. A command object (`Command<IDevice>`, or anything with `Execute(device)`) is executed |
| `WaitFor(bytes, timeout)` / `WaitForString(text, timeout)` | waits until the data arrives and cuts what was received behind it (what came after stays) |
| `HasData()` | is received data waiting? |
| `Connect()`, `Disconnect()`, `IsConnected`, `EnsureConnected()` | the connection (a GPIO port is always connected) |
| `IsShared`, `PortName()`, `Availability()`, `TestAvailability()` | as before ([fire – Language Specification (v0.1)](../spec/SPEC.md) 8.16) |

## The drivers of the standard libraries

| Driver | Import | Devices |
|---|---|---|
| `SerialDriver` | `devices` | the serial ports of the platform and `loopback:echo` (on DOS: `COM1`..`COM4` - the UART at 115200 baud 8N1, received through its interrupt into a buffer of 2 KB - and the printer ports `LPT1`..`LPT3`, output only). In the editor these are the editor's devices: they stay connected after the run and the editor traces their packets. Without any `AddDriver` the program gets this driver the first time it asks. |
| `GpioDriver(width = 32)` | `gpio` | a port per GPIO chip: `gpioa`, `gpiob`, ... in the order of `Gpio.Board.Chips()`. `sim` (`gpio:sim`) is the simulated chip, called as the chip itself (`Gpio.Board.DefaultChip()`). `Read()` gives all lines as an `int` (bit n = line n) and `Write(int)` sets them. A port that cannot be read or written as a whole (a missing or busy line) throws `NotSupportedException`. `PinAt(n)` gives one line as a `Gpio.Pin`. |
| `I2cDriver(speed = 100000)` | `i2c` | the buses (`i2c-1`, `sim`). A bus has no data of its own, so its `Read`/`Write` are `NotSupported`. `bus.At(0x48)` or `DeviceManager.Get("i2c:i2c-1/0x48")` gives an `I2c.Target`, whose `Read()` reads `ReadSize` bytes and whose `Read(n)` reads n. It also has `Write(bytes)`, `WriteRead(bytes, n)`, `ReadRegister`, `WriteRegister`. |
| `UsbDriver()` | `usb` | the USB devices of the bus (`usb:sim` - the simulated echo device -, `usb:001:004`) as `Usb.Port`. `Connect()` opens the device and takes the first interface with bulk endpoints; `Write(bytes)` sends to its bulk OUT endpoint, `Read()` returns what came on its bulk IN endpoint (an empty buffer when nothing came, after about a millisecond). `Description()` gives vendor:product and the product name; `Opened` the `Usb.Device` for control and interrupt transfers. See [USB devices](usb.md). |
| `SpiDriver()` | `spi` | the SPI devices (`spidev0.0`, `sim`) as `SpiDevice`. `Read()`/`Read(n)` read while sending zeros, and there are `Write(bytes)`, `Transfer(bytes)`, `WriteRead(bytes, n)`. `Mode`, `Speed` and `LsbFirst` can be set before the device is opened on first use. |

## Drivers of your own

```fire
#import "devices"

class Thermometer : Device {
    construct(Driver driver) : base(driver, "thermo0") { }
    public override any Read() { return 21 }          // ask the hardware here
}
class ThermometerDriver : Driver {
    construct() : base("thermo") { }
    public override undefined Refresh(bool fastScan = true) {
        if (this.Find("thermo0") == undefined) { this.Add(new Thermometer(this)) }
    }
}
DeviceManager.AddDriver(new ThermometerDriver())
print(DeviceManager.Get("thermo:thermo0").Read())
```

`Refresh` adds the devices it finds with `Add`. `Find(name)` may make a device on demand: `I2cDriver` does this for `bus/0x48`. `Get` asks `Find` when the
identifier starts with the driver's name.

A device may override `Description()` (a short text: the device list of the IDE shows it next to the name).

## Drivers in packages and the device manager of spark

A library lists the drivers it offers in its project file - the classes, each made with `new Class()`:

```json
{ "name": "fire-usb", "type": "library", "import": "usb", "drivers": [ "UsbDriver" ] }
```

Importing the package **registers no driver**: the program adds it, `DeviceManager.AddDriver(new UsbDriver())`. A program that imports a package with drivers and
makes none of its objects gets the warning `E6004` at the `#import` (lax and strict mode, the build goes on: [the rule](../tools/errors.md#device-drivers-that-are-imported-not-added-e6004)) -
a driver made anywhere in the program counts (in a variable, a field, a method, a class derived from it, a library of the project that adds it), and so does a
program that uses the package directly without the device framework (`new Gpio.Pin("sim", 1)`, `Gpio.Board.Chips()`). A library project that imports the package
is not warned (its program adds the driver), nor a program that gets the package only through a library or another package.

The list goes into the package (`drivers` of the import in `package.json`). **spark in fire** loads the drivers of all installed packages when it starts and with
*Devices > Reload Package Drivers*: it writes a small program (the driver agent of `tools/spark/services/58_packagedrivers.fire`: a project that imports the packages and
adds each driver), builds it with forge, runs it in the VM and talks to it over standard input and output; a driver that does not compile or cannot be made is left out
(the agent is built again without it) and named in the Output panel ([spark](../tools/spark.md#devices-spark-in-fire)). What follows described the **C# spark** (removed on 22.12.2026; spark in fire took its agent and its protocol, the code names are the C# ones):
spark loaded the drivers of all installed packages when it starts: a fire program of its
own (the *driver agent*, `fire.Tooling.PackageDriverAgent`, compiled by forge) imports the packages, adds every driver to its `DeviceManager` and answers the device manager of spark,
whose tree then shows their devices next to the serial ports - connect, disconnect, check availability, packet trace and terminal work as for those. A driver that
cannot be made (a class that is not there, a constructor that throws) is left out and reported in the status bar; the others go on. After installing or removing a
package, **Reload Package Drivers** (the button with the circular arrow in the device panel, or its context menu) loads them again. The standard libraries `gpio`,
`i2c`, `spi` and `usb` list their drivers.

The drivers of a package come to the agent as a **fire plugin** ([Native code](../language/18-native-code.md) "fire plugins"): the prelude of the import is compiled once, for
the VM, as a plugin of its own (`NativeBuilder.WriteVmPlugin`; its natives - C or C++ - are those of the package's library for the VM, named in the plugin by their
path) and kept in the user-wide cache (`<cache>/driver-plugins/<key>/`, `ember cache clean` empties it). The key covers the build of fire, the package and its version,
its prelude, the preludes it imports (and theirs) and the path of its library - a changed package is a new plugin. The agent imports the modules the plugin was built
against (`devices`, `time`, ...), loads it with `Library.Load` and makes each driver with `Reflect.New` (a class the manifest names without its namespace is found by
its last part). A plugin that does not load (another interface of a module, a native the agent cannot have) is reported (`note: ...` on the agent's messages): the
agent starts again and imports that package the old way (`#import`), as it does when the plugin cannot be built. `FIRE_DRIVER_PLUGINS=0` (or `UsePlugins = false`)
always takes the old way. Tested without a window: `FIRE_TESTS_ONLY=drivers` (the plugin of `usb` in the cache, the agent with plugins and with `#import` -
the same drivers and devices, `usb:sim` with connect/send/echo, a driver that is not there -, all drivers of the standard packages, a cached plugin that no longer fits).

The agent is a program of its own: a device it holds open is busy for a program that runs at the same time (disconnect it in the device manager first).

## The terminal

**Open Terminal** (device panel: the speech bubbles, or the context menu of a device) opens a window for the device: what the device sends and what is sent to it -
also by a running program - in blocks per direction (`<<` received, `>>` sent), shown as **ASCII** (control characters as `<0D>`; a CR before an LF is left out) or as
**Hex** like a hex editor: per line the offset, 16 bytes in hex separated by spaces (a wider gap after 8) and the 16 characters. Below, a line to send: **ASCII**
(with `\r`, `\n`, `\t`, `\xNN` and a line ending of choice: none, LF, CR, CR+LF) or **Hex** (`48 65 6C 6C 6F`, `48656C`, `0x0D,0x0A`). Enter sends; a device that is not
connected is connected first. `Show sent` hides what was sent, `Follow` keeps the end in view, `Clear` empties the window.

## The host

`DeviceManager.Host` (a `DeviceHost`) is what the program's host offers:

- `DefaultIdentifier()`: the default device the editor chose. Without a host (a native build, or the VM without `FIRE_DEVICE_HOST`) it comes from the environment
  variable `FIRE_DEFAULT_DEVICE` (in a native build the define of the same name when the variable is not set).
- `Trace(device, sent, data)`: the packets of the GPIO, I2C and SPI devices. The editor traces its serial devices itself.
- `Report(identifier, sent, data)`: tells the editor what happened on a device that lives **in the program** (`Trace` calls it with the identifier of the device): `data`
  are bytes, a text, or an `int` - the levels of a GPIO port, sent as the text `#` and the number. It does something only when `DeviceHost.TakesReports()` is true - the
  program runs in the VM under an editor with a device host (spark) - and does not wait for an answer; the editor shows the report in its packet trace and in its
  device list under that identifier. The simulated GPIO chip reports itself this way (`Gpio.SimLink`, as `gpio:sim`, [GPIO](gpio.md)).
- `DevicesChanged(list)`: the device list after `AddDriver`/`Refresh`.

`Device.Default` and `DeviceManager.Default` give the device with the default identifier. A program (or a test) may set a host of its own:
`DeviceManager.Host = new MyHost()`.

A program that spark runs in the VM reaches spark's devices through `FIRE_DEVICE_HOST` (the list, connect, read and write, the default device, the packet trace -
[spark](../tools/spark.md#devices-spark-in-fire)); `DeviceManager.IsShared()` is true then. Without a host (`forge run`, a test) the program in the VM has the serial ports
of the machine itself, as a native program has (`FIRE_DEVICES`; `loopback:echo` comes from spark's loopback device then, or from `-DFIRE_DEVICES="\"loopback,serial\""`
in a native build). The environment variable `FIRE_DEVICES` (a list of driver names, `serial,loopback`) chooses the drivers of a program without host - in the VM and,
over the define, in a native build. spark sets `FIRE_DEVICES` and `FIRE_DEFAULT_DEVICE` for every program it starts, and its host passes on only the devices of those
drivers: a program sees the same devices and the same `Device.Default` with the host and without it (natively, or with the host switched off).

## Simulations that run alongside

`Simulation` is something simulated that runs next to the program - a circuit at the simulated GPIO chip, I2C bus and SPI device (`circuit.RunAlongside()`,
[Circuits](../circuits/README.md)). `Simulation.Start(s)` makes an object of a class derived from it the one that runs, `Simulation.Stop()` ends it, `Simulation.Current()` gives it.
The simulated devices call `Simulation.Touch()` before every access of the program; it calls `Advance()` of the running simulation, which catches up with the time.
