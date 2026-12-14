# ESP32

`-t esp32` builds the program as a component of an [ESP-IDF](https://docs.espressif.com/projects/esp-idf/) project; spark builds, flashes, runs and
debugs it on the board over its serial port.

## Setup

1. Install ESP-IDF (5.x; tested with 5.5) and note its folder (the one with `export.sh` / `export.bat`).
2. In spark: *Tools > Toolchain Settings > ESP32 Board* - the ESP-IDF folder (empty: `IDF_PATH`).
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
build into an ESP-IDF project (`main` component plus a `CMakeLists.txt`; for a project in `native/out/esp32/idf` beside the project file, kept between runs so `idf.py` builds incrementally and `sdkconfig` stays - forge does not take it as source - for a single file in the temporary folder), runs `idf.py -p <port> flash` (ESP-IDF exported), connects over the serial line and debugs as on this
machine: breakpoints, stepping, variables, the board's console in the **Output** panel and the input field as the board's standard input ([spark, "Debugging on a remote target"](../tools/spark.md),
[protocol](../spec/NATIVE_DEBUG_PROTOCOL.md)). *Not tried on a board*: the debug build, the UART frames and the late `hello` are tested with the VM as a fake board and the C of the agent compiles
for the ESP8266 SDK; the ESP32 build of the agent and the flash were not run here.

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
