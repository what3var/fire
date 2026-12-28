# The standard library

## Always available

Every program has, without an import:

| Name | What |
|---|---|
| `print(value)` | writes a value and a line break |
| `Math` | `Sqrt`, `Abs`, `Min`, `Max`, `Clamp`, `Sign`, `Round`, `Floor`, `Ceiling`, `Sin`, `Cos`, `Tan`, `Asin`, `Acos`, `Atan`, `Atan2`, `Log`, `Log10`, `Exp`, `PI`, `E` - see below |
| `Bits` | `PopCount`, `LeadingZeros`, `TrailingZeros`, `RotateLeft`, `RotateRight`, `ReverseBytes`, `ReverseBits`, `Extract`, `Insert`, the IEEE bits of a float: `FromFloat64`/`ToFloat64`, `FromFloat32`/`ToFloat32`, `FromFloat16`/`ToFloat16` (half precision) - see [Bit functions](03-operators.md#bit-functions) |
| `StringBuilder` | collects text: `Append`, `AppendLine`, `Length`, `Clear`, `ToString` - see [Strings](06-strings.md#joining) |
| `List<T>`, `Dictionary<K, V>`, `HashSet<T>`, `Owns` | lists, dictionaries and sets - see [Arrays and lists](07-arrays-and-lists.md#lists-listt) |
| `Environment` | the arguments of the program, environment variables, `Exit` - see below |
| `Library`, `LibraryException` | a native library loaded while the program runs: `Library.Load(path).Get(name, signature)`, or a fire plugin (`lib.Classes()`, `lib.IsPlugin`, `lib.Unload()`) - see [Native code](18-native-code.md#loading-a-library-while-the-program-runs-libraryload) and [fire plugins](18-native-code.md#fire-plugins) |
| `IEnumerable<T>`, `IEnumerator<T>`, `IReadOnlyList<T>` | the interfaces of `foreach`, and of what is read by its index - see [Interfaces and generics](09-interfaces-and-generics.md#ienumerable) |
| `Exception` and the runtime exceptions | see [Exceptions](14-exceptions.md#errors-of-the-runtime) |
| `Takes` | what travels along with `TakeTo` & co. - see [Ownership](13-ownership.md) |
| `Channel<T>`, `Channel.Pair<A, B>()`, `Completion`, `CancellationSource`, `CancellationToken` | queues between threads, a value another task delivers, cancellation - see [Threads and actors](15-threads-and-actors.md#channels) |
| `Expression`, `LambdaExpression`, `ExpressionVisitor`, `ExpressionRewriter` | expression trees (`lambda expression<T>`) - see [Lambdas](12-lambdas.md#expression-trees-lambda-expressiont) |
| `Word` | `Word.Bits`, the width of the machine word - see [Types](02-types.md#the-machine-word-word) |
| `ICommand`, `Command`, `ICommand<T>`, `Command<T>` | a command as an object: a lambda with `Execute()` |
| `int.Parse`, `int.TryParse`, the same of `float` and `word` | the number a text is - see [Strings](06-strings.md#numbers-from-text) |
| methods of `string`, `char`, `int` | `ToUpper`, `Split`, `ToInt`, `ToFloat`, `Join`, `ToChar`, ... - see [Strings](06-strings.md) |
| `Resource` | `new Resource("file.png")` embeds a file of the project into the program at compile time |

## Libraries: `#import`

A library is switched on with `#import "name"` at the top of a file. The standard libraries come as packages that are installed with the editor
(the first start of `spark` or `ember` installs them); further packages can be installed with `ember`.

| Import | Contents |
|---|---|
| `"time"` | `Sleep(duration)`, `DateTime` (`Now`, `UtcNow`, `Today`, `Parse`, arithmetic), `TimeSpan` |
| `"random"` | `PseudoRandom`: `Next()`, `Next(max)`, `Next(min, max)`, `NextFloat()`, `NextBool()`, `Pick(list)`, `Shuffle(list)` (a `List` or an array); `Guid`: `NewGuid()`, `Parse`, `TryParse`, `ToString("D"/"N"/"B"/"P")` - see Random numbers (`docs/stdlib/more.md`) |
| `"json"` | `Json.Serialize(value)`, `Json.Deserialize<T>(text)`, `Json.Parse(text)` (`JsonObject`), `[NonSerialized]`/`[JsonName "x"]` on fields, `JsonNode` (read strictly or with comments and trailing commas, written compact or indented) - see JSON (`docs/stdlib/json.md`) |
| `"regex"` | regular expressions: `new Regex(pattern, options)`, `IsMatch`, `Match` (groups, named groups), `Matches`, `Replace` (`$1`, `${name}`), `Split`, `Regex.Escape` - a backtracking subset of .NET's syntax, see Regular expressions (`docs/stdlib/regex.md`) |
| `"circuits"` | circuit simulation after Falstad: `Circuits.Circuit`, parts (`Resistor`, `Capacitor`, `Inductor`, sources, `Switch`) with ports, nested circuits, `Scope`, `Multimeter`, `Fft`; the units of `units.electrical` and `dB` - see Circuits (`docs/circuits/README.md`) |
| `"units.electrical"` | the electrical units `V`, `A`, `Ohm`, `F`, `H`, `W`, `Hz` with their prefixes; `circuits` and `gpio` bring them along - see [Units](05-units.md#the-electrical-units) |
| `"testing"` | namespace `Testing`: `Assert` (`AreEqual`, `IsTrue`, `Throws`, ...) for the tests that `forge test` runs - see Testing: forge test (`docs/tools/testing.md`) |
| `"linq"` | queries over arrays, lists and `IEnumerable`s - see [Arrays and lists](07-arrays-and-lists.md#queries-import-linq) |
| `"process"` | `Process.Run(file, args)` (exit code and output), `Process.Start` with pipes as IO streams, `WaitForExit`, `Kill`, the output line by line as events - see Processes: (`docs/stdlib/process.md`); elevated: `Process.RunElevated`, `StartElevated`, `IsElevated`, `Which` |
| `"setup"` | for a first-start assistant: `Setup.ProgramStamp` (did an update replace the program?), `Setup.Tools.Find`/`InstallPlan`/`Install` (git and other tools, per package manager) - see `docs/stdlib/setup.md` |
| `"hash"` | `Hash.Sha256.HexOf(data)` / `.Of(data)` (also `Sha1`, `Sha384`, `Sha512`, `Md5`), `Hash.Crc32.Of`, `Hash.Adler32.Of`, `Hash.Hmac`, incremental hashers (`Update`, `Finish`), `Hash.Hex`; data is bytes, a string (UTF-8) or a stream - see Hash functions (`docs/stdlib/hash.md`) |
| `"compression"` | `Compression.GZip.Compress/Decompress` (also `Deflate`, `ZLib`), `GZipStream`/`DeflateStream`/`ZLibStream` as IO streams, Zip archives: `Zip.Archive.Open`/`Create`, `Entries`, `ExtractTo`, `Add`, `CreateFromDirectory`, tar and .tar.gz archives to read: `Tar.Archive.Open`, `ExtractTo` - see Compression, Zip and Tar (`docs/stdlib/compression.md`) |
| `"reflection"` | `Type`, `Member`, `Reflect`, selectors - see [Probes and reflection](16-probes-and-reflection.md) |
| `"io"` | namespace `IO`: streams (`MemoryStream`, your own), text (`TextReader`, `TextWriter`, `Utf8`), console input and output (`Stdio`) |
| `"console"` | the text console: `Console.Write`/`WriteAt` in colour (`ConsoleColor`), `Clear`, the cursor, single keys (`ReadKey`, `KeyAvailable`, `ConsoleKey`) - see The text console (`docs/stdlib/console.md`) |
| `"machine"` | namespace `Machine`: the hardware of the PC on dos16 - ports (`Port`), physical memory (`Memory`), `Cpu` (CPUID), hardware interrupts (`Irq`), `Cmos`, `Speaker`, `Pci` - see The hardware of the PC (`docs/stdlib/machine.md`) |
| `"dos"`, `"xms"` | under DOS: interrupts with registers (`Dos.Interrupt`, `DosRegisters`), DOS memory and vectors; blocks of extended memory above 1 MB (`XmsBlock`) - see DOS and XMS (`docs/stdlib/dos.md`) |
| `"x86"` | the modes of the x86 processor on dos16: protected and long mode, memory above 1 MB - see The modes of the x86 processor (`docs/stdlib/x86.md`) |
| `"filesystem"` | the file system in namespace `IO`, named like .NET: `File`, `Directory`, `Path`, `FileStream` - see Files, directories and paths (`docs/stdlib/filesystem.md`) |
| `"ui.docking"` | namespace `UI.Docking`: a `DockManager` for tool windows (docked, tabbed, floating) and movable toolstrips with an overflow menu, a `StatusBar` - see Docking (`docs/ui/docking.md`) |
| `"dialogs"` | open, save and folder dialogs and message boxes: `Dialogs.OpenFileDialog`, `SaveFileDialog`, `FolderBrowserDialog`, `MessageBox` - see Dialogs (`docs/ui/dialogs.md`) |
| `"i18n"` | translated texts per domain and culture (`I18n.Text`, `Format`, `Plural` with the rules of CLDR), the current culture (`I18n.Culture`, from the system, switchable with an event and bindings), numbers, percentages, sizes, dates and times written for a culture - see Translations (`docs/i18n/README.md`) |
| `"net"` | namespace `Net`: TCP clients and servers, UDP, DNS |
| `"http"` | namespace `Http`: HTTP client and server (HTTPS with `"tls"`) |
| `"tls"` | namespace `Tls`: encrypted connections |
| `"net.channel"` | `Net.Channel<T>`: a channel between programs over TCP (`docs/networking/net-channel.md`) |
| `"http.pages"`, `"http.rpc"`, `"http.data"` | FXML views as web pages, methods of `[Remote]` classes over HTTP, a database connection for each request - see HTTP (`docs/networking/http.md`) |
| `"mcp"` | the Model Context Protocol, client and server (`docs/networking/mcp.md`) |
| `"data"` | namespace `Data`: databases - SQL, rows as objects, mapping, queries, migrations; the drivers are `"data.sqlite"`, `"data.mysql"`, `"data.postgres"`, `"data.sqlserver"`, `"data.memory"` - see Databases (`docs/data/README.md`) |
| `"ai"`, `"ai.agent"`, `"ai.models"` | a small language model on the CPU, an agent with tools, the models to download (`docs/ai/README.md`) |
| `"devices"` | the device framework: `Device`, `Driver`, `DeviceManager` (`AddDriver`, `Get`), serial ports (`SerialDriver`) - see Devices (`docs/devices/README.md`) |
| `"gpio"`, `"i2c"`, `"spi"`, `"wifi"` | hardware access on boards like the Raspberry Pi and the ESP32; `GpioDriver`, `I2cDriver`, `SpiDriver` make them devices of the device framework - once the program adds them (`DeviceManager.AddDriver(new GpioDriver())`; importing registers no driver: a program that imports `gpio`, `i2c`, `spi` or `usb` and makes nothing of it gets the warning `E6004`) |
| `"graphics"` | framebuffers, drawing, images, fonts |
| `"windows"` | a window for a framebuffer, keyboard, mouse, touch and joystick events, files and text dropped from other programs, `Clipboard` (text); `WindowManager` cycles windows (`window.Show()` goes on - a manager nobody runs gets a thread of its own; `window.Show(true)` is modal; `window.Run()` is the start of the program, on this thread) |
| `"ui"` | the UI library (controls, layout, styles, data binding, `.fxml` markup) |
| `"ui.code"`, `"markdown"`, `"circuits.ui"`, `"ui.host"` | a code editor (`docs/ui/code.md`), Markdown as a tree, HTML and a control (`docs/ui/markdown.md`), a circuit as a live schematic and its parts as they look (`docs/circuits/README.md`), a program of another process shown in a control (`docs/ui/host.md`) |
| `"audio"` | sound output |
| `"usb"` | USB devices (libusb, WinUSB): control, bulk and interrupt transfers, bulk endpoints as a stream |
| `"tracker"` | a MOD music player |
| `"scene3d"`, `"scene3d.effects"`, `"scene3d.physics"`, `"scene3d.terrain"` | 3D scenes, particles, bodies that move and collide, landscapes (`docs/graphics/3d.md`) |
| `"automation"` | what a build or publish script of a project asks forge to do (`docs/packages/automation.md`) |
| `"platform"` | the folders of the system, shortcuts, file types, installed programs, PATH, and installing and removing a program: `Platform.Installation` (`docs/packages/platform.md`) |
| `"forge"`, `"script"`, `"generator"` | the compiler in a program, scripts run in this process, source generators of packages (`docs/packages/README.md`) |

## Examples

### Math

```fire
print(Math.Sqrt(16))                // 4
print(Math.Sqrt(9m * 1m))           // 3m - the root of the unit too
print(Math.Abs(-2.5m))              // 2.5m
print(Math.Max(1m, 50cm))           // 1m
print(Math.Round(2.5))              // 3 - halves away from zero
print(Math.Floor(2.7m))             // 2m
print(Math.Sin(Math.PI / 2))        // 1
print(Math.Atan2(1m, 1m) * 4)       // 3.141592653589793
print(Math.Sum([1, 2, 3]))          // 6
print(Math.Sum([1m, 50cm]))         // 150cm - converted like `1m + 50cm`
print(Math.Average([1, 2]))         // 1.5
print(Math.Max([1m, 150cm, 20cm]))  // 150cm
var weights = new List<any>()
weights.Add(1.5kg)
weights.Add(500g)
print(Math.Min(weights))            // 500g
```

- `Round`, `Floor` and `Ceiling` keep the unit; an `int` stays an `int`. `Abs`, `Min`, `Max`, `Clamp` work on every number with or without unit.
- `Sum`, `Average`, `Min` and `Max` with **one** argument take an array or a `List` of numbers (`Min(a, b)` and `Max(a, b)` with two compare two
  values). Units are handled like `+` and `<`: they must have the same dimension (an `UnitMismatchException` otherwise) and are converted. `Sum` of
  an empty array is `0`; `Average`, `Min` and `Max` of an empty one are an `ArgumentException`, so is anything that is not an array or a `List` and
  an element that is not a number. `Average` is a `float`; `Min` and `Max` give the element itself (in its unit).
- `Sqrt` takes the root of the unit as well; a unit without a root (`m`) is an `ArgumentException`.
- `Sin`, `Cos`, `Tan` take radians; the angle and exponential functions take a number without unit and give a `float`. `Atan2(y, x)` takes two
  values of the same dimension.

### Environment

`Environment` describes the process the program runs in:

| Member | What |
|---|---|
| `Environment.Args` | the arguments of the program as a `string[]`, without the program's name |
| `Environment.ProgramPath` | the path of the running executable: of a built program (`forge build`, VM or native) the program itself; under `forge run` (and *Run* in spark), which run the source in the virtual machine `fire`, the path of `fire` - not of the source file |
| `Environment.Get(name)` | the value of an environment variable, `undefined` if it is not set |
| `Environment.Set(name, value)` | sets a variable for the program and the processes it starts; `undefined` removes it |
| `Environment.Variables` | all variables as a `Dictionary<string, string>` (sorted by name) |
| `Environment.Exit(code)` | ends the program with an exit code (like `terminate(code)`) |
| `Environment.NewLine` | `"\r\n"` on Windows, `"\n"` elsewhere |
| `Environment.Platform` | `"windows"`, `"linux"`, `"macos"`, `"wasm"`, `"esp32"`, `"freertos"`, ... |

```fire norun
if (Environment.Args.length == 0) {
    print("usage: greet <name>")
    Environment.Exit(2)
}
var greeting = Environment.Get("GREETING")
if (greeting == undefined) { greeting = "Hello" }
print(greeting + ", " + Environment.Args[0])
```

The arguments come from the command line: `forge run greet.fire -- Ada` (everything after `--`), a built program `greet Ada`, in spark *Run > Program
Arguments...*, in a project `settings.arguments` (Projects and solutions (`docs/tools/projects.md`)). A program on a board (ESP32, FreeRTOS) has no arguments. In the virtual machine
`Set` changes only the program's view of the variables (not the environment of spark or `forge`); a native program changes its process's environment.

### Time

More in [Time](20-time.md).

```fire
#import "time"
var start = DateTime.Now
Sleep(50ms)                         // a duration with a unit: ms, s, min, h
var span = DateTime.Now - start     // a TimeSpan
print(span.TotalMilliseconds > 40)  // True
```

### Random numbers

```fire
#import "random"
var rnd = new PseudoRandom(42)      // with a seed: always the same sequence
var dice = rnd.Next(1, 7)           // 1 ... 6
print(dice >= 1 && dice <= 6)
var names = new List<string>(["Ada", "Grace", "Linus"])
print(rnd.Pick(names))
var cards = [1, 2, 3, 4, 5]
rnd.Shuffle(cards)                  // arrays work as well
print(rnd.Pick(cards) >= 1)
```

`new PseudoRandom()` without a seed starts from the current time.

### Files

```fire
#import "filesystem"
var path = IO.Path.Combine(IO.Path.GetTempPath(), "fire-doc.txt")
IO.File.WriteAllText(path, "hello file")
print(IO.File.ReadAllText(path))
print(IO.File.Exists(path))         // True
IO.File.Delete(path)
```

`IO.File`: `Exists`, `Size`, `GetLastWriteTime`, `Delete`, `Copy`, `Move`, `ReadAllText`, `WriteAllText`, `AppendAllText`, `ReadAllLines`, `WriteAllLines`, `ReadAllBytes`,
`WriteAllBytes`, `OpenRead`, `OpenText`, `CreateText`, `AppendText`. `IO.Directory`: `Exists`, `CreateDirectory`, `Delete`, `Move`, `GetFiles`, `GetDirectories`, ... `IO.Path`:
`Combine`, `GetFileName`, `GetFileNameWithoutExtension`, `GetExtension`, `ChangeExtension`, `GetDirectoryName`, `GetFullPath`, `GetRelativePath`, `GetTempPath`, ...
Errors are `IO.IOException`s (`FileNotFoundException`, `DirectoryNotFoundException`, ...).

### Dialogs

```
#import "dialogs"
var path = Dialogs.OpenFileDialog.Show("Text files|*.txt|All files|*.*")   // undefined when cancelled
if (path != undefined) { print(IO.File.ReadAllText(path)) }
if (Dialogs.MessageBox.Show("Quit?", "Demo", Dialogs.MessageBoxButtons.YesNo) == Dialogs.DialogResult.Yes) { print("bye") }
```
Streams are closed by their destructor when their owner ends (see [Ownership](13-ownership.md)).

## More documentation

The libraries for graphics, UI, network, devices, sound and 3D have their own documents in the `docs` folder of the repository, one folder per topic
(`docs/ui`, `docs/graphics` - with fonts and 3D scenes -, `docs/networking`, `docs/audio` - with the tracker -, `docs/devices` - with USB -,
`docs/stdlib` - with resources); `docs/README.md` lists them. The editor completes the members of every
imported library while you type and shows their documentation comments.

## Exercises

1. Measure how long a loop of one million additions takes with `DateTime.Now`.
2. Simulate 1000 throws of two dice with `PseudoRandom` and count how often each sum appears.
3. Write the multiplication table into a text file and read it back line by line with `ReadAllLines`.
