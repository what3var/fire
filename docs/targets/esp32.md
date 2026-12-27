# ESP32

`-t esp32` builds the program as a component of an [ESP-IDF](https://docs.espressif.com/projects/esp-idf/) project; spark builds, flashes, runs and
debugs it on the board over its serial port.

## Setup

1. Install ESP-IDF (5.x or 6.x; tested with 5.5 and 6.1) - the easiest way is spark's setup wizard: its page **Additional targets** (also
   *Tools > Install Additional Targets...*) ticks **ESP32 boards** and installs the **newest stable ESP-IDF** that Espressif's installer EIM offers
   (read from EIM's own list `https://dl.espressif.com/dl/esp-idf/idf_versions.json` - a release `v<numbers>`, no pre-release -, not a version fire pins; v6.1.1 in
   12/2026, shown on the card; when the list cannot be read - offline, a mirror without it - the minimum **v6.1.1** is taken and the card says so) with its tools through EIM
   into `Toolchains/esp/<version>/esp-idf` next to forge (about 3 GB) - when the path of `Toolchains` has no space and no parenthesis and can be written; else into
   `C:\Espressif\<version>\esp-idf` (Windows) or `~/esp/<version>/esp-idf` ([a path with a space](#a-path-with-a-space)). The **ESP32 boards** card
   installs the common chips of that release: `esp32`, `esp32s2`, `esp32s3`, `esp32c3`, `esp32c6` (the same ones are the minimum when the list cannot be read). The
   rarer chips are a card of their own, **Further ESP32 chips** ([below](#further-chips)); the preview chips of a release - `esp32s31`, `esp32c5`, `esp32c61` -
   are on neither card. spark's target is `esp32`, the other chips are there for `idf.py set-target`.
   **The tools stay where Espressif keeps them:** EIM puts the compilers, OpenOCD, the Python environment and its record `eim_idf.json` into its own place
   (`~/.espressif/tools` on Linux and macOS - checked with EIM 0.23: `idfToolsPath` of `eim_idf.json`, with `-p` pointing elsewhere -, `C:\Espressif\tools` on
   Windows, `--esp-idf-json-path` of `eim install`), not into `Toolchains`; only the SDK itself goes into `Toolchains`. On Windows EIM also installs the
   programs it needs (git, Python - `-a true`, so ESP-IDF needs no Python step of fire); on Linux and macOS git, cmake, ninja, flex, gperf, ccache, dfu-util and Python 3 must be installed already (the
   step says so when EIM stops for it; Linux users manage their packages themselves). Or with EIM yourself (Windows: `C:\esp\v6.1.1\esp-idf`). spark finds it by
   itself ([below](#how-spark-finds-esp-idf)); it does not have to be exported and need not be on the `PATH`.
2. Only when it is somewhere else: in spark *Tools > Options > Boards > ESP-IDF folder* (`spark.idfPath` in spark's `settings.json`) - the folder with
   `tools/idf.py` (its `tools` folder itself is taken as well). The line below the field says which ESP-IDF spark takes.
   ESP-IDF is the SDK of the **ESP32 family only**. An **ESP8266** board is the target `esp8266` and needs
   [ESP8266_RTOS_SDK](esp8266.md#setup) - its own field below that one ([below](#esp-idf-or-esp8266_rtos_sdk)).
3. Plug in the board. The serial port and the baud rate are chosen in the *Remote* tool strip; the project's own are in *Project > Project Properties... > Native & Toolchain*
   (empty: the only USB serial port, 115200).

## First program

```fire
#import "time"

for (var i = 0; i < 5; i++) {
    print("Hello from the ESP32 " + i)
    Sleep(500ms)
}
```

In spark: choose the target **esp32** in the target box of the *Run* tool strip, then the **Interface** (serial port) and its baud rate in the *Remote* tool strip that appears, then **Start** (F5). spark builds a debug
build into an ESP-IDF project (`main` component plus a `CMakeLists.txt`; for a project in `out/natives-debug/esp32/idf` beside the project file, kept between runs so `idf.py` builds incrementally; *Clean* saves its `sdkconfig` as `native/esp32/sdkconfig`, which is used from then on, [build folders](../tools/projects.md#build-folders) - for a single file in the temporary folder), runs `idf.py -p <port> flash` (with ESP-IDF's environment, [below](#how-spark-finds-esp-idf)), connects over the serial line and debugs as on this
machine: breakpoints, stepping, variables, the board's console in the **Output** panel and the input field as the board's standard input ([spark, "Debugging on a remote target"](../tools/spark.md),
[protocol](../spec/NATIVE_DEBUG_PROTOCOL.md)). *Not tried on a board*: the debug build runs under spark's debugger in Espressif's QEMU ([below](#the-debugger-in-qemu)); the
UART frames and the late `hello` are tested with the VM as a fake board as well; the flash (`idf.py flash`) and a real board were not tried here.

### Further chips

The card **Further ESP32 chips** (unticked at first) is `esp32c2`, `esp32h2`, `esp32p4` and whatever else EIM's list names as supported by the newest stable release
(its list has no flag for preview chips: fire's own allow-list leaves out `esp32s31`, `esp32c5`, `esp32c61`; the minimum names `esp32c2`, `esp32h2`, `esp32p4`).

**What they cost.** Almost nothing. In `tools/tools.json` of ESP-IDF v6.1.1 the toolchain `riscv32-esp-elf` (394 MB, with its debugger 43 MB; Linux x64, macOS 398 + 55 MB, Windows 964 + 45 MB) lists the targets `esp32c2`, `esp32c3`,
`esp32c6`, `esp32h2`, `esp32p4` (and `esp32s2`/`esp32s3` for their RISC-V ULP coprocessor) - one toolchain for all of them - and OpenOCD, the ROM ELFs and `clangd` are for all chips. The
ESP32 card installs `esp32c3` and `esp32c6`, so **after it every further chip already has its tools** and the card says *no extra download*; the SDK itself (`components` for every
chip) is the same. (Measured from the tools list of v6.1.1; not an installation run to the end here, [below](#what-was-checked).)

**What ticking does.**

| The machine has | The card | Ticked |
| --- | --- | --- |
| no ESP-IDF | *no extra download*, "ticked alone this installs ESP-IDF for all chips" | the step of the ESP32 card runs with **all** chips (`eim install -t esp32,esp32s2,esp32s3,esp32c3,esp32c6,esp32c2,esp32h2,esp32p4`), the title says *ESP-IDF v... (ESP32 and further chips)*, the sum is the 3 GB of ESP32; the card has no step of its own - the simplest consistent rule: the SDK is needed anyway |
| an ESP-IDF with the RISC-V compiler (installed by spark, or by EIM for `esp32c3`/`esp32c6`) | **installed** (its folder), not ticked again | nothing |
| an ESP-IDF **without** it (made for `esp32` and `esp32s3` only) | about 450 MB (Windows: 1 GB - its archive of the compiler is 964 MB): *EIM adds the RISC-V compiler to that installation* | the step runs the same `eim install -p <folder> -i <version> -t <all chips>` against the SDK that is there |
| an ESP-IDF that is not in `<folder>/<version>/esp-idf` (an unpacked one, `/opt/esp-idf`, `IDF_PATH`) and has no RISC-V compiler | not installable: the card says to run `idf_tools.py install riscv32-esp-elf riscv32-esp-elf-gdb` yourself, or to let spark install ESP-IDF | - |

**How spark knows they are there.** The same lookup as the other cards: ESP-IDF is found as [below](#how-spark-finds-esp-idf), then its RISC-V compiler `riscv32-esp-elf/<version>` is looked for - the version
that `tools/tools.json` of that ESP-IDF recommends (a compiler of another version does not count; any version when the file cannot be read) - in the tools folders `<folder>/<tool>/<version>` of
EIM (`idfToolsPath` of the record in `eim_idf.json`; `EimTools` of `EspIdfInstall`), `<IDF_TOOLS_PATH>/tools`, the portable tools folder next to the SDK and `~/.espressif/tools`
(`C:\Espressif\tools` on Windows). That is the check `eim list-tools` does itself (observed with EIM 0.23.4: a folder `<idfToolsPath>/<tool>/<version>`). The folder of an installation is also kept in `spark.targetFolderEsp32more`; the choice in `spark.targetsChosen` (`esp32more`).

**Why EIM again.** `idf_tools.py install --targets=...` would also write `idf-env.json` with *only those targets*, and ESP-IDF's `export` then leaves out the tools of the others (the Xtensa
compiler of `esp32`); EIM's activation script would not know a tool that was added behind its back. EIM itself, run again for the same `-p` and `-i`, **goes on with the SDK that is there** (EIM 0.23.4 said:
*The install directory is already there, so installation continues*), installs the tools that are missing and writes its record and activation script again.

#### What was checked

Checked against the real thing: the list of versions of EIM (`idf_versions.json`: which chips v6.1.1 and v5.5.6 offer), `tools/tools.json` of ESP-IDF v6.1.1 (the targets and sizes of every tool - the
claim *no extra download*), EIM 0.23.4's `list-tools` against a fake record (where it looks for a tool, the layout above) and the source of `idf_tools.py` v6.1.1 (`--targets` writes `idf-env.json`).
**Not checked:** an installation run to the end - `github.com` (the clone of the SDK) cannot be reached from the machine this was built on, only `dl.espressif.com` -, so that EIM goes on over an SDK
that is there, installs the missing compiler and rewrites its activation script is EIM's documented behaviour and its message above, not something seen to finish. The tests use a fake EIM (a shell script)
and fake tools folders.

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
   `C:\Espressif\*\esp-idf`, `C:\Espressif\esp-idf` (where the setup wizard puts it), `C:\Espressif\frameworks\esp-idf-*`, `%USERPROFILE%\.espressif\frameworks\esp-idf-*`; Linux/macOS `~/esp/esp-idf`, `~/esp/*/esp-idf`,
   `~/.espressif/*/esp-idf`, `~/.espressif/frameworks/esp-idf-*`, `/opt/esp-idf`, `/opt/esp/esp-idf`; then `Toolchains/esp-idf` and
   `Toolchains/esp/*/esp-idf` next to spark and forge - of all of them the **highest version** (`tools/cmake/version.cmake`, else the folder name:
   v6.1.1 is above v5.5, v5.10 above v5.9).

**Toolchains next to forge and a copy of it:** `Toolchains/esp/<version>/esp-idf` and `Toolchains/esp/*/esp-idf` are looked at in every case, also for an ESP-IDF that
the wizard did not install - an unpacked or copied one, a portable copy of the whole `Toolchains` folder (on a stick, on another machine: nothing is stored
as an absolute path, the search is relative to the folder of forge and to the `Toolchains` of the user, `%LOCALAPPDATA%\fire\Toolchains` or `~/.local/share/fire/Toolchains`).
The tools of Espressif are taken where Espressif puts them (`~/.espressif`, `%USERPROFILE%\.espressif`, EIM's activation script, an `IDF_TOOLS_PATH` of the
machine), so nothing is set for them. **Only** when a tools folder lies next to the SDK - `Toolchains/esp/<version>/.espressif` (or `<version>/tools` with
`python_env` or `dist` in it, or `Toolchains/esp/.espressif`; it must exist and hold `tools`, `python_env`, `dist` or `idf-env.json`) - the command begins with
`IDF_TOOLS_PATH=<that folder>` (PowerShell `$env:IDF_TOOLS_PATH = '...'; ` before the export script, bash `export IDF_TOOLS_PATH='...'; `), neither with EIM's activation
script (it sets the tools itself) nor against an `IDF_TOOLS_PATH` of the machine.

### A path with a space

ESP-IDF before 5.0 does not run from a path with a space or a parenthesis (ESP8266_RTOS_SDK v3.4 does not either - [esp8266.md](esp8266.md#a-path-with-a-space)); for 5.x Espressif's
guide for Windows still asks for a path of ESP-IDF and Python without spaces and parentheses and of at most 90 characters. The setup wizard puts ESP-IDF only into a
path of that kind (`Toolchains/esp` when it is clean and writable, else `C:\Espressif` on Windows, `~/esp` elsewhere; the page asks for a folder when none of them can be
used). With an ESP-IDF 5.0 or later in a path with a space spark only warns, softly, before a build or a flash: *Warning: the ESP-IDF path contains a space: <path>.
Espressif recommends a path without spaces and parentheses (on Windows at most 90 characters); if the build or the flash fails, install the SDK in a folder without them ...* -
whether 5.x runs for good from such a path is **not tested** here; before 5.0 (or a version that cannot be read) the warning says it will not. The run goes on either
way, and a failed flash adds *- the SDK path contains a space: <path>* to its message.

Nothing found: the flash fails with *ESP-IDF not found: set IDF_PATH (or "idfPath" in spark's settings) ... Looked in: ...* and the list of what was
looked at.

### ESP-IDF or ESP8266_RTOS_SDK

The two SDKs of Espressif look alike (both have `tools/idf.py`, `export.sh`, `idf.py build flash`) but build different chips: **ESP-IDF** (4.x, 5.x,
6.x) the ESP32 family, **ESP8266_RTOS_SDK** (v3.4: `components/esp8266`, its version in `components/esp8266/include/esp_idf_version.h` - its
`tools/cmake/version.cmake` says 4.0, the ESP-IDF it was forked from) only the ESP8266. The lookup is **per target**: `esp32` takes only ESP-IDF, `esp8266`
only ESP8266_RTOS_SDK ([esp8266.md](esp8266.md#how-spark-finds-esp8266_rtos_sdk)). When only the other kind is there, the run stops **before the build**
with what is missing - for an ESP8266 on a machine with only EIM's ESP-IDF:

> The target esp8266 needs ESP8266_RTOS_SDK; found only ESP-IDF v6.1.1 (ESP32 family) at C:\esp\v6.1.1\esp-idf. Install ESP8266_RTOS_SDK or set its
> folder in Options > Boards (or pick target esp32 for an ESP32 board).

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

- **`float` is 32 bits** (the FPU of the ESP32 is single precision); `int` stays 64 bits unless `#intwidth 32`. The length of an array needs no setting (`#arraywidth` matters below 32 bits only).
- **Libraries:** `print`, `io`, `filesystem`, `devices`, `time`, `reflection`, `linq` and the packages (`net`, `http`, `tls`, `wifi`, `gpio`, `i2c`,
  `spi`, `audio`, `json`, ...). `graphics`, `windows` and `ui` are not available on the target.
- **Threads** are FreeRTOS tasks (stack 8 KB, `stackBytes` of the target); the program runs on a task of its own with `FIRE_MAIN_STACK_BYTES`
  (16 KB) because the main task of ESP-IDF has only 3.5 KB.
- **Memory:** a heap that is used up is the catchable `OutOfMemoryException` with a reserve of 4 KB, in a program that catches it (`"memoryReserve"` of
  the project, `0`: none); it belongs to the thread whose allocation failed - [Memory and stack](../language/14-exceptions.md#running-out-of-memory-or-stack). There is no stack guard.
- **WiFi first, then the network:** [`WiFi.Station`](../networking/wifi.md) joins, then `net`, `http` and `tls` work (lwIP, mbedTLS).
- **Pins:** GPIO through the driver of ESP-IDF, [software PWM](../devices/gpio.md#software-pwm) through a `gptimer`; I2C bus 0 on GPIO 21/22, bus 1 on 18/19; SPI hosts 2 and 3; sound as PWM on a pin
  (`new Audio.Output(25)`). The pins can be changed with defines of the target ([GPIO](../devices/gpio.md), [I2C](../devices/i2c.md),
  [SPI](../devices/spi.md), [audio](../audio/README.md)). Add the components the packages name (`esp_wifi`, `esp_driver_i2c`, ...).
- **Tested** in Espressif's QEMU emulator (output like the VM); the drivers of WiFi, GPIO, I2C, SPI and PWM are written against the IDF API and
  compiled, not yet tried on a real board.

## The debugger in QEMU

`tools/tests/esp32-qemu-debug.sh <forge> [<work folder>]` runs spark's debugger against a debug build in Espressif's QEMU: it builds
`tools/spark/services/testing/fake/esp32_debug.fire.txt` the way spark does (`forge build -t esp32 -m DEBUG --debug-info -o <project>/main`, `idf.py build`),
merges the flash image (`esptool merge_bin --fill-flash-size 4MB`) and runs the test `DebugTests.UartEsp32Qemu` of spark's services with it. The test starts
`qemu-system-xtensa -nographic -machine esp32 -drive file=flash.bin,if=mtd,format=raw -serial tcp:127.0.0.1:PORT,server=on,wait=on` (QEMU waits for the
line before the chip starts: nothing of the boot is lost) and puts spark's `DebugUart` on the other end of the TCP connection (an `ISerialLink` of the test
instead of the serial port): the board's log (`main_task: Calling app_main()`), the agent's `hello` (engine native, target esp32, transport uart), a
breakpoint in a function, its scopes, the call stack, the globals, step over, step out, continue to the next hit, an evaluation there, the program's output
lines between the frames (`Hello, World!`, `total 3 big 1234567890123 f 1.5`) and the end with exit code 0. The script needs ESP-IDF 5.x with its
environment and the QEMU of `idf_tools.py install qemu-xtensa` (`FIRE_TEST_QEMU_XTENSA` names it when it is not on the PATH); without them it says
*skipped*, and so does the test without the image (`FIRE_TEST_ESP32_FLASH`). Run 12/2026 with ESP-IDF v5.5.1 and QEMU `esp_develop_9.0.0_20240606`:
passed (33 s). With `CONFIG_NEWLIB_NANO_FORMAT=y` and the runtime of before, the same image made the fault of the ESP8266 board
([ESP8266, Debugging](esp8266.md#debugging-what-was-tested-and-how)): a hello that is no JSON, a program that waits for the debugger - spark says so now.
What QEMU does not show: the USB-serial bridge of a board, its reset by RTS/DTR and the timing of a real flash.
