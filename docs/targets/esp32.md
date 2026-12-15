# ESP32

`-t esp32` builds the program as a component of an [ESP-IDF](https://docs.espressif.com/projects/esp-idf/) project; spark builds, flashes, runs and
debugs it on the board over its serial port.

## Setup

1. Install ESP-IDF (5.x or 6.x; tested with 5.5) - the easiest way is spark's setup wizard: its page **Additional targets** (also
   *Tools > Install Additional Targets...*) ticks **ESP32 boards** and installs ESP-IDF v5.5 with its tools through Espressif's installer EIM into `Toolchains/esp/<version>/esp-idf`
   next to forge (about 2.6 GB; where that folder cannot be written: `~/esp/<version>/esp-idf`). On Windows EIM also installs the programs it needs (git, Python); on Linux and macOS git, cmake, ninja, flex, gperf, ccache, dfu-util and Python 3 must be installed already (the step says so when EIM stops for it). Or with EIM yourself (Windows: `C:\esp\v6.1.1\esp-idf`). spark finds it by
   itself ([below](#how-spark-finds-esp-idf)); it does not have to be exported and need not be on the `PATH`.
2. Only when it is somewhere else: in spark *Tools > Options > General > ESP-IDF folder* (`spark.idfPath` in spark's `settings.json`) - the folder with
   `tools/idf.py` (its `tools` folder itself is taken as well). The line below the field says which ESP-IDF spark takes.
   ESP-IDF is the SDK of the **ESP32 family only**. An **ESP8266** board is the target `esp8266` and needs
   [ESP8266_RTOS_SDK](esp8266.md#setup) - its own field below that one ([below](#esp-idf-or-esp8266_rtos_sdk)).
3. Plug in the board. The serial port and the baud rate are in *Project > Properties > Native & Toolchain > Board (ESP32)*; *auto* finds the only USB
   serial port.

## First program

```fire
#import "time"

for (var i = 0; i < 5; i++) {
    print("Hello from the ESP32 " + i)
    Sleep(500ms)
}
```

In spark: choose the target **esp32** in the *Build* tool strip, then the **Interface** (serial port) and its baud rate that appear next to it, then **Remote**. spark builds a debug
build into an ESP-IDF project (`main` component plus a `CMakeLists.txt`; for a project in `native/out/esp32/idf` beside the project file, kept between runs so `idf.py` builds incrementally and `sdkconfig` stays - forge does not take it as source - for a single file in the temporary folder), runs `idf.py -p <port> flash` (with ESP-IDF's environment, [below](#how-spark-finds-esp-idf)), connects over the serial line and debugs as on this
machine: breakpoints, stepping, variables, the board's console in the **Output** panel and the input field as the board's standard input ([spark, "Debugging on a remote target"](../tools/spark.md),
[protocol](../spec/NATIVE_DEBUG_PROTOCOL.md)). *Not tried on a board*: the debug build, the UART frames and the late `hello` are tested with the VM as a fake board and the C of the agent compiles
for the ESP8266 SDK; the ESP32 build of the agent and the flash were not run here.

### How spark finds ESP-IDF

spark (`Spark.Services.EspIdfLookup`, `tools/spark/services/56_espidf.fire`) takes the first of these that has `tools/idf.py` (a `.../esp-idf/tools` folder
counts as its parent) and **is an ESP-IDF** - a folder with `components/esp8266` is an ESP8266_RTOS_SDK and is never taken for an esp32
([below](#esp-idf-or-esp8266_rtos_sdk)):

1. the **ESP-IDF folder** of spark's settings (`spark.idfPath`);
2. an **exported** ESP-IDF - `IDF_PATH` is set and `idf.py` is on the `PATH` (Windows: `idf.py.exe`): idf.py is called as it is, nothing else is done;
3. `IDF_PATH` (not exported);
4. the installations of **EIM** (Espressif's installer) in `eim_idf.json` - Windows `C:\Espressif\tools\eim_idf.json` and
   `%USERPROFILE%\.espressif\tools\eim_idf.json`, Linux/macOS `~/.espressif/tools/eim_idf.json`: the one EIM selected (`idfSelectedId`), else the
   highest version;
5. the usual folders - Windows `C:\esp\*\esp-idf`, `C:\esp\esp-idf`, `%USERPROFILE%\esp\*\esp-idf`, `%USERPROFILE%\esp\esp-idf`,
   `C:\Espressif\frameworks\esp-idf-*`, `%USERPROFILE%\.espressif\frameworks\esp-idf-*`; Linux/macOS `~/esp/esp-idf`, `~/esp/*/esp-idf`,
   `~/.espressif/*/esp-idf`, `~/.espressif/frameworks/esp-idf-*`, `/opt/esp-idf`, `/opt/esp/esp-idf`; then `Toolchains/esp-idf` and
   `Toolchains/esp/*/esp-idf` next to spark and forge - of all of them the **highest version** (`tools/cmake/version.cmake`, else the folder name:
   v6.1.1 is above v5.5, v5.10 above v5.9).

Nothing found: the flash fails with *ESP-IDF not found: set IDF_PATH (or "idfPath" in spark's settings) ... Looked in: ...* and the list of what was
looked at.

### ESP-IDF or ESP8266_RTOS_SDK

The two SDKs of Espressif look alike (both have `tools/idf.py`, `export.sh`, `idf.py build flash`) but build different chips: **ESP-IDF** (4.x, 5.x,
6.x) the ESP32 family, **ESP8266_RTOS_SDK** (v3.4: `components/esp8266`, its version in `components/esp8266/include/esp_idf_version.h` - its
`tools/cmake/version.cmake` says 4.0, the ESP-IDF it was forked from) only the ESP8266. The lookup is **per target**: `esp32` takes only ESP-IDF, `esp8266`
only ESP8266_RTOS_SDK ([esp8266.md](esp8266.md#how-spark-finds-esp8266_rtos_sdk)). When only the other kind is there, the run stops **before the build**
with what is missing - for an ESP8266 on a machine with only EIM's ESP-IDF:

> The target esp8266 needs ESP8266_RTOS_SDK; found only ESP-IDF v6.1.1 (ESP32 family) at C:\esp\v6.1.1\esp-idf. Install ESP8266_RTOS_SDK or set its
> folder in Options > General (or pick target esp32 for an ESP32 board).

(and the same the other way round). Without this, ESP-IDF v6 built the ESP8266 project as an ESP32 (*Creating ESP32 image*, a bootloader for the ESP32) and
ninja stopped with *BUG: component_requirements.py: cannot match original component filename for source component main* - the hint module of ESP-IDF
tripping over a header of the ESP8266 SDK that ESP-IDF does not have. The `CMakeLists.txt` spark writes for an esp32 run stops at once when `IDF_PATH` is
an ESP8266_RTOS_SDK (the one forge writes for an esp8266 when it is not); a `CMakeLists.txt` an earlier spark wrote is brought up to date when it is
unchanged, one you edited stays.

idf.py then runs with ESP-IDF's environment (cmake, ninja, the Xtensa/RISC-V compilers, its Python), set up for this one call:

- **Windows**: `powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -Command "<text>"` - the text dot-sources EIM's activation script of that
  installation (`activationScript` of `eim_idf.json`, a `.ps1`) or ESP-IDF's own `export.ps1`, then calls `idf.py` and ends with its exit code. For
  `C:\esp\v6.1.1\esp-idf` without an EIM script the text is

  ```powershell
  . 'C:\esp\v6.1.1\esp-idf\export.ps1' | Out-Null; $global:LASTEXITCODE = 1; $c = Get-Command idf.py -ErrorAction SilentlyContinue; if ($c -and ($c.CommandType -eq 'Alias' -or $c.CommandType -eq 'Function' -or $c.Source -like '*.exe')) { idf.py '-p' 'COM3' 'flash' } else { $p = 'python'; if ($env:IDF_PYTHON_ENV_PATH) { $p = Join-Path $env:IDF_PYTHON_ENV_PATH 'Scripts\python.exe' }; & $p 'C:\esp\v6.1.1\esp-idf\tools\idf.py' '-p' 'COM3' 'flash' }; exit $LASTEXITCODE
  ```

  When the script sets up `idf.py` as an alias, a function or `idf.py.exe`, that one is called; otherwise - `tools\idf.py` is a Python script, which
  Windows cannot start by itself - it runs through the Python of ESP-IDF's environment (`IDF_PYTHON_ENV_PATH\Scripts\python.exe`, else `python` of the PATH).

  Every path and argument is a PowerShell literal in single quotes (a quote in it doubled), so the text has no double quote and the quoting of the
  command line has nothing to escape in it - also for folders with spaces. (Only an ESP-IDF older than 4.0, without `export.ps1`, takes
  `cmd.exe /d /c call <export.bat> >nul && idf.py ...`.)
- **Linux/macOS**: `bash -c 's="$1"; shift; a=("$@"); set --; . "$s" >/dev/null 2>&1 || { ...; exit 1; }; exec idf.py "${a[@]}"' fire-idf <export.sh or
  EIM's activate_idf_*.sh> -p /dev/ttyUSB0 flash` - the script is sourced without arguments, idf.py replaces the shell (its exit code is the one of the
  command).

From the command line:

```bash
forge build hello.fire -t esp32 -o hello/main
```

writes the component `main` (the C files and a `CMakeLists.txt`). Next to it, `hello/CMakeLists.txt`:

```cmake
cmake_minimum_required(VERSION 3.16)
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(hello)
```

then `idf.py build flash monitor` in `hello/`.


What ends up in the image (measured 12/2026 with ESP-IDF v6.1.1, the same GPIO program as on the [ESP8266](esp8266.md#memory)): `blink.bin binary size
0x39ba0 bytes. Smallest app partition is 0x100000 bytes. 0xc6460 bytes (77%) free.` - 231 KB, 23 % of the 1 MB app partition (the debug build of spark's
*Remote* 0x52a00, 32 %). The largest parts: the fire runtime with the program (`libmain`) 77 KB, `esp_stdio` 31 KB, FreeRTOS 18 KB, `spi_flash`,
`esp_hw_support`, `esp_system`, newlib and `heap` 12-14 KB each, the GPIO driver 6 KB; no WiFi, lwIP or Bluetooth. The line `Bootloader binary size
0x6530 bytes. 0xad0 bytes (10%) free.` of every ESP-IDF build is the **bootloader** in its own 28 KB partition, not the program.
## Specifics

- **`float` is 32 bits** (the FPU of the ESP32 is single precision); `int` stays 64 bits unless `#intwidth 32`.
- **Libraries:** `print`, `io`, `filesystem`, `devices`, `time`, `reflection`, `linq` and the packages (`net`, `http`, `tls`, `wifi`, `gpio`, `i2c`,
  `spi`, `audio`, `json`, ...). `graphics`, `windows` and `ui` are not available on the target.
- **Threads** are FreeRTOS tasks (stack 8 KB, `stackBytes` of the target); the program runs on a task of its own with `FIRE_MAIN_STACK_BYTES`
  (16 KB) because the main task of ESP-IDF has only 3.5 KB.
- **WiFi first, then the network:** [`WiFi.Station`](../networking/wifi.md) joins, then `net`, `http` and `tls` work (lwIP, mbedTLS).
- **Pins:** GPIO through the driver of ESP-IDF; I2C bus 0 on GPIO 21/22, bus 1 on 18/19; SPI hosts 2 and 3; sound as PWM on a pin
  (`new Audio.Output(25)`). The pins can be changed with defines of the target ([GPIO](../devices/gpio.md), [I2C](../devices/i2c.md),
  [SPI](../devices/spi.md), [audio](../audio/README.md)). Add the components the packages name (`esp_wifi`, `esp_driver_i2c`, ...).
- **Tested** in Espressif's QEMU emulator (output like the VM); the drivers of WiFi, GPIO, I2C, SPI and PWM are written against the IDF API and
  compiled, not yet tried on a real board.
