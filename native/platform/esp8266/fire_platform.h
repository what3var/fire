/* fire native platform package "esp8266": FreeRTOS in the ESP8266_RTOS_SDK (the ESP-IDF style SDK of the ESP8266: `idf.py`, CMake, FreeRTOS, lwIP). The
 * layer is the one of ESP32 (the stack of a task is given in bytes, the headers live under `freertos/`) with what the Xtensa L106 core lacks and its 80 KB of
 * RAM ask for:
 *   - one core: FIRE_THREAD_CORE does not exist (xTaskCreatePinnedToCore is not used);
 *   - no atomic instructions (the L106 has no S32C1I): the __atomic_* calls of the runtime are library calls there, and the SDK's libraries do not have
 *     them: fire_atomic_esp8266.h implements them for one core by masking the interrupts for the few instructions of the read-modify-write;
 *   - small stacks: a fire thread has FIRE_THREAD_STACK_BYTES = 4096 (the target configuration), the program's own task FIRE_MAIN_STACK_BYTES = 8192;
 *   - the full printf of newlib: the SDK's default is the nano printf (CONFIG_NEWLIB_NANO_FORMAT), which has neither 64-bit integers - "%lld" writes "ld"
 *     and takes the wrong arguments after it (a "%s" behind it crashes) - nor floats. The runtime formats both with snprintf (the debugger's JSON too: with
 *     the nano printf its hello was no JSON and spark never connected). forge's sdkconfig.defaults turns it off and forge fixes a sdkconfig that has it on;
 *     a build that still has it stops here. */
#ifndef FIRE_PLATFORM_ESP8266_H
#define FIRE_PLATFORM_ESP8266_H
#ifndef FIRE_FREERTOS_STACK_BYTES
#define FIRE_FREERTOS_STACK_BYTES 1
#endif
#define FIRE_PLAT_NAME "esp8266"
#include "../freertos/fire_platform.h"
#include "fire_atomic_esp8266.h"
#include "sdkconfig.h"
#if defined(CONFIG_NEWLIB_NANO_FORMAT) && !defined(FIRE_NANO_PRINTF_OK)
#error "fire needs the full printf of newlib on the ESP8266: turn CONFIG_NEWLIB_NANO_FORMAT off (idf.py menuconfig > Component config > Newlib > nano formatting; or delete the project's sdkconfig - forge's sdkconfig.defaults has it off)"
#endif
#endif
