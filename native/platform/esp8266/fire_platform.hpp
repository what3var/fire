// fire native platform package "esp8266": FreeRTOS in the ESP8266_RTOS_SDK. Like "esp32" (the stack of a task is given in bytes, the headers live under
// `freertos/`), and one core without atomic instructions: see fire_platform.h.
#pragma once
#ifndef FIRE_FREERTOS_STACK_BYTES
#define FIRE_FREERTOS_STACK_BYTES 1
#endif
#include "../freertos/fire_platform.hpp"
