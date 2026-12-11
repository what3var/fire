/* fire net package: the selector of "esp8266": the network in C for the net bridge (lwIP sockets of the ESP8266_RTOS_SDK, the same API as ESP-IDF's; the connection
 * itself is brought up by the program or by the wifi package). lwIP of the SDK is built for little memory: few sockets (CONFIG_LWIP_MAX_SOCKETS, 6 in the
 * generated sdkconfig.defaults) and small windows. */
#ifndef FIRE_NET_ESP8266_H
#define FIRE_NET_ESP8266_H
#include <lwip/sockets.h>
#include <lwip/netdb.h>
#define FIRE_NET_LWIP 1
#include "fire_net_sockets.h"
#endif
