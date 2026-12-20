#!/bin/sh
# spark's debugger over the UART of an ESP32 in QEMU (docs/targets/esp32.md "The debugger in QEMU"): builds tools/spark/services/testing/fake/esp32_debug.fire.txt as
# a debug build for the target esp32 (forge build -t esp32 -m DEBUG --debug-info -o <work>/idf/main, then idf.py build in that project, as spark does), merges the
# flash image (esptool merge_bin, 4 MB) and runs the test DebugTests.UartEsp32Qemu with it: QEMU's UART 0 on TCP, DebugUart of spark on the other end.
#
#   tools/tests/esp32-qemu-debug.sh <forge> [<work folder>]
#
# Needs ESP-IDF (5.x) with its environment (idf.py and xtensa-esp32-elf-gcc on the PATH, IDF_PATH) and Espressif's QEMU (qemu-system-xtensa of
# github.com/espressif/qemu - `idf_tools.py install qemu-xtensa`; FIRE_TEST_QEMU_XTENSA names it when it is not on the PATH). forge test needs what it
# always needs for spark's services (FIRE_MARKUP_SOURCES=<repository>/packages, FIRE_DISPLAY=headless). Without ESP-IDF or QEMU it says so and ends with 0.
set -e
if [ $# -lt 1 ]; then sed -n '2,11p' "$0" | sed 's/^# \{0,1\}//'; exit 2; fi
forge=$1
root=$(cd "$(dirname "$0")/../.." && pwd)
work=${2:-$(mktemp -d)}
qemu=${FIRE_TEST_QEMU_XTENSA:-$(command -v qemu-system-xtensa || true)}
if ! command -v idf.py >/dev/null 2>&1 || [ -z "$IDF_PATH" ]; then echo "skipped: no ESP-IDF (idf.py, IDF_PATH) - run ESP-IDF's export.sh first"; exit 0; fi
if [ -z "$qemu" ] || [ ! -x "$qemu" ]; then echo "skipped: no qemu-system-xtensa (Espressif's QEMU; FIRE_TEST_QEMU_XTENSA)"; exit 0; fi
mkdir -p "$work/idf"
cp "$root/tools/spark/services/testing/fake/esp32_debug.fire.txt" "$work/esp32_debug.fire"
printf 'cmake_minimum_required(VERSION 3.16)\ninclude($ENV{IDF_PATH}/tools/cmake/project.cmake)\nproject(esp32_debug)\n' > "$work/idf/CMakeLists.txt"
"$forge" build "$work/esp32_debug.fire" -t esp32 -m DEBUG --debug-info -o "$work/idf/main"
(cd "$work/idf" && { [ -f sdkconfig ] || idf.py set-target esp32; } && idf.py reconfigure build)
(cd "$work/idf/build" && python -m esptool --chip esp32 merge_bin --fill-flash-size 4MB -o "$work/flash.bin" @flash_args)
FIRE_TEST_ESP32_FLASH="$work/flash.bin" FIRE_TEST_ESP32_SOURCE="$work/esp32_debug.fire" FIRE_TEST_QEMU_XTENSA="$qemu" \
    "$forge" test "$root/tools/spark/services/services.fireproj" --filter "DebugTests.UartEsp32Qemu"
