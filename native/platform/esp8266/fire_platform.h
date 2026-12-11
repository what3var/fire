/* fire native platform package "esp8266": FreeRTOS in the ESP8266_RTOS_SDK (the ESP-IDF style SDK of the ESP8266: `idf.py`, CMake, FreeRTOS, lwIP). The
 * layer is the one of ESP32 (the stack of a task is given in bytes, the headers live under `freertos/`) with what the Xtensa L106 core lacks and its 80 KB of
 * RAM ask for:
 *   - one core: FIRE_THREAD_CORE does not exist (xTaskCreatePinnedToCore is not used);
 *   - no atomic instructions (the L106 has no S32C1I): the __atomic_* calls of the runtime are library calls there, and the SDK's libraries do not have
 *     them: fire_atomic_esp8266.h implements them for one core by masking the interrupts for the few instructions of the read-modify-write;
 *   - small stacks: a fire thread has FIRE_THREAD_STACK_BYTES = 4096 (the target configuration), the program's own task FIRE_MAIN_STACK_BYTES = 8192. */
#ifndef FIRE_PLATFORM_ESP8266_H
#define FIRE_PLATFORM_ESP8266_H
#ifndef FIRE_FREERTOS_STACK_BYTES
#define FIRE_FREERTOS_STACK_BYTES 1
#endif
#define FIRE_PLAT_NAME "esp8266"
#include "../freertos/fire_platform.h"
#include "fire_atomic_esp8266.h"
#endif
