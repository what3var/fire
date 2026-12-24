# Software PWM for the package `gpio`

**Status: decided and built on 24 December 2026; not tried on hardware yet** (no board, no Raspberry Pi: section 7 says what was tested and how). The owner's request and answers are in [DECISIONS](../DECISIONS.md)
("SoftPWM im Paket `gpio`"). How to use it: [GPIO](../devices/gpio.md#software-pwm).

```fire
#import "gpio"

Gpio.Pwm.Frequency = 200Hz                      // for every pin that has none of its own

var led = new Gpio.Pin(17).Pwm()                // an output with PWM, starts at 0
led.Value = 0.25                                // a float is the share itself: 25 %
led.Value = 64                                  // an int is a step of the range (0 to 255): 25 %

var servo = new Gpio.Pin(18).Pwm(50Hz)          // its own frequency
servo.Duty = 0.075                              // 1.5 ms of 20 ms
```

## 1. Why in software

Hardware PWM is tied to a few pins and few channels (two on most Raspberry Pis, none on an ESP8266), often shares one frequency between them, and on
Linux it is another interface with its own permissions and a setup of the board. Software PWM works on every line that can be an output, with any mix of
frequencies, and the same on every platform. The price is precision (section 5).

## 2. The value

- **`Value` takes an `int` or a `float`, and the type decides**: a `float` is the share, 0.0 to 1.0; an `int` is a step of the pin's **range**, 0 to 255
  unless `Pwm(range: 100)` says otherwise. `Value = false` and `true` are 0 and 100 %. Anything else is an `ArgumentException`.
- **The trap**: `led.Value = 1` is 1/255, `led.Value = 1.0` is full on. This follows from "int or float". `Duty` is there for code that wants to be
  unmistakable.
- **`Duty`** is the same as a plain `defined float` from 0 to 1, to read and to write. An `int` given to it becomes a `float` (`Duty = 1` is full on).
  Reading always goes through `Duty`; `Value` is only for writing, because its type would be `any`.
- **Outside the range the value is clamped** (`1.02` is 1.0, `-3` is 0): it usually comes out of a calculation, and a motor control must not end over a
  rounding error. `NaN` is an `ArgumentException`, so is `undefined`.
- 0 and 100 % are constant levels without edges. A new value counts **from the next period on**: no pulse is cut or doubled.

`Write(true/false)` on a PWM pin means 100 % or 0. `Read()` gives the level at this moment. `Toggle()` is an error there (code 1). `Input()` and
`Output()` end the PWM of the pin, `Close()` too; the line is low first.

## 3. The frequency

The nearest one that is set counts:

| Where | How | For |
|---|---|---|
| the pin | `Pwm(50Hz)`, `pin.Frequency = 50Hz` | this line |
| the chip | `Gpio.Pwm.SetFrequency("gpiochip0", 100Hz)`, `port.PwmFrequency = 100Hz` on a `Gpio.Port` | all lines of the device without their own |
| the program | `Gpio.Pwm.Frequency = 200Hz` | everything else; 200 Hz at the start |

Setting one of them works at once for the running pins that depend on it (from their next period); the duty stays. `undefined` takes a setting back.
200 Hz is above what the eye sees as flicker and cheap enough for a dozen lines. The type is `float:Hz`, so a number without a unit is refused. `1kHz`
is another dimension than `Hz` today (measured: `1kHz:Hz` gives `1Hz` and `TC053`), so people write `1000Hz`. The package does not declare `Hz` with its prefixes: a unit
that two imports declare is an error (E3000), and `circuits`, which imports `gpio`, declares it. With `circuits` imported `2kHz` works here, too.

## 4. How it works

The edges are made in C, below the fire code: a loop in fire (`Sleep` counts in milliseconds) cannot do it, and the PWM has to go on while the program
computes, waits or paints.

- **One scheduler for all PWM pins** keeps the next edge of each pin in order, sets all lines that are due and waits for the next one. Different
  frequencies need nothing special. While no pin has a duty between 0 and 100 %, nothing runs.
- The pins **start their periods shifted** against each other, so that ten LEDs do not all switch on at the same moment.

| Platform | What drives the scheduler |
|---|---|
| Linux | one thread that sleeps until the next edge is due (`pselect` on an `eventfd`, so a new value or a signal wakes it; the due times are absolute and do not drift), with real-time priority where the user may have it, else the normal one |
| ESP32 | one hardware timer (`gptimer`) of its own, the edges are set in its interrupt |
| ESP8266 | the hardware timer FRC1, likewise (free in ESP8266_RTOS_SDK v3.4: only its infrared transmitter uses it; `fire_gpio_esp8266.h` has the sources) |
| `sim` | no thread: level and edges are computed from the clock when somebody asks |
| Windows, macOS, DOS | there are no chips but `sim` |

**The simulated chip:** `Gpio.Sim.Duty(line)` and `Gpio.Sim.Frequency(line)` give what the program set (also through a wire), so tests do not have to measure.
`Level` and `Read` move with the clock. For spark the program reports the duty when it changes, not every edge; the Devices panel shows it as a percentage.

**The end:** when the program ends, also through an exception, the PWM lines go low. After `kill -9` or a power cut they stay as they were: a heater or a
motor needs a protection of its own in any case.

## 5. Limits

- On **Linux** the edges come late by what the system needs to wake the thread: usually some ten microseconds, under load milliseconds. LEDs, fans, heating
  and motors with a driver do not mind; a **servo** can twitch, and exact pulses are out of reach.
- The limits are 1 Hz to 1 kHz on Linux and to 5 kHz on the ESP chips; outside, an `ArgumentException`. These numbers are estimates and get
  corrected by measuring on a real board. A program or chip frequency above 1 kHz is refused while a running PWM line of Linux would have to follow it. Of the GPIO backends only the one of the ESP8266 has run on a board so far, and only its outputs.
- At 200 Hz a step of 1/255 is 20 µs: on Linux very small values get uneven. A lower frequency makes them better.

**Hardware PWM later:** the interface leaves room for it (`Pwm(..., hardware: true)`, an exception where the line has none). It would help servos. Not part of this concept.

## 6. The parts

- `packages/gpio/native/fire_gpio_pwm.h`: the scheduler, without a platform (the order of the edges, shifted periods, new values, late edges).
- `fire_gpio_pwm_linux.h` (the thread), the end of `fire_gpio_esp8266.h` and of `fire_gpio_esp32.h` (the timers), `fire_bridge_gpio.h` (the frequencies, the
  simulated chip), `gpio.fire` (`Gpio.Pwm`, `Pin.Pwm`, `Value`, `Duty`, `Frequency`).
- A late edge does not move the periods after it. A pulse that would be over before it can begin keeps its length; a pin that is late by a whole period begins
  anew, nothing is made up for.

## 7. What was tested

- The scheduler with a clock and lines of the test, and the thread with lines of the test while pins are changed, stopped and freed, with the address and the
  thread sanitizer; low lines after `exit`, SIGTERM and SIGINT: `tests/linkage/gpio-pwm`.
- The language side and the simulated chip in the VM and natively: `tests/cases/native/5760` to `5763`. The Devices panel: `tools/spark/services/testing/devices_tests.fire`
  and `tools/spark/app/testing/devices_tests.fire`.
- The ESP8266 part was compiled (syntax only, with the compiler of a PC) against the headers of ESP8266_RTOS_SDK v3.4, the ESP32 part against the `gptimer` header of ESP-IDF 5.0, 5.5 and 6.0
  and stand-ins for the rest. **Neither has been built for its chip or run.**
- **Still to do on hardware**: how late the edges are on a Raspberry Pi, the limits of 1 kHz and 5 kHz, the load of the interrupt on an ESP8266 beside WiFi.
