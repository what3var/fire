# Circuits (`#import "circuits"`)

Circuit simulation after the model of Paul Falstad's circuit simulator. A circuit is made of **parts** with **ports**; connected ports form a **node**. Every
time step the circuit is solved (modified nodal analysis; capacitors and inductors with the trapezoidal rule), and every port knows the voltage of its node, every
part its current. Instruments record and measure what happens.

The circuits and parts are written in fire; the steps run in a kernel of the package written in C (C99; `packages/circuits/native/fire_bridge_circuits.h`). The first step after a change **compiles** the circuit into a plan for
the kernel (see [Speed](#speed)): in the virtual machine a step of a circuit with 40 unknowns takes about 2 µs instead of more than a millisecond.

```fire
#import "circuits"

var c = new Circuits.Circuit("rc")
any source = c.Add(new Circuits.VoltageSource(5V))
any r = c.Add(new Circuits.Resistor(1kOhm))
any cap = c.Add(new Circuits.Capacitor(1uF))
source.A.Connect(r.A)
r.B.Connect(cap.A)
cap.B.Connect(c.Ground)
source.B.Connect(c.Ground)

c.TimeStep = 10us
var scope = new Circuits.Scope(c)
scope.Voltage("out", cap.A!Circuits.Port)
c.Run(5ms)
print(scope.Last("out"))        // 4.966...: five time constants
```

## Units

The package brings the electrical units of [`units.electrical`](../language/05-units.md#the-electrical-units) along: `V`, `A`, `Ohm`, `F`, `H`, `W` and `Hz`, each with the prefixes of fire (`4.7kOhm`, `10uF` or `10µF`, `1mH`, `2kHz`,
`100mA`). `Ohm` is `V/A`, `F` is `A*s/V`, `H` is `V*s/A`. Every value may also be a plain number in SI units (`new Circuits.Resistor(220)`); a value of the wrong
kind is an `ArgumentException` (`new Circuits.Resistor(3V)`). Properties give their values with units (`r.Resistance` is `1000Ohm`, `port.Voltage` is `5V`); the
methods ending in `Raw` give plain numbers (volts, amperes, seconds).

## Ports and nodes

| | |
|---|---|
| `port.Connect(other)` | a wire: both ports are one node from now on (returns `port`) |
| `port.IsConnected(other)` | are they on the same node? |
| `port.Voltage` / `port.Raw()` | the voltage of its node against ground after the last step |
| `part.A`, `part.B` | the two ports of a two-terminal part (`A` is the positive side) |
| `part.PortAt("a")` / `part.PortAt(0)`, `part.Ports()` | a port by name or number, all ports |
| `circuit.Ground` | the ground (0 V); nested circuits share the ground of the outermost one |

## Parts

| Part | |
|---|---|
| `Resistor(r)` | `Resistance` |
| `Capacitor(c, initial = 0)` | `Capacitance`; `initial` is its voltage at time 0 |
| `Inductor(l, initial = 0)` | `Inductance`; `initial` is its current at time 0 |
| `VoltageSource(v)` | DC; `Level`. `A` is the positive pole, `Current` the current it drives out of `A`. `Output = false` (every voltage source has it) disconnects it, as the button of a power supply does. `CurrentLimit` (every voltage source has it; 0, the default: none) is the most current it gives: a load that wants more gets this current and the voltage that goes with it, one that wants less has the full voltage. With a limit a DC source is a power supply for the bench and takes no current back: a load with a higher voltage, a battery, keeps its voltage and gets 0 A, as behind a diode without a drop (a negative voltage: the same, mirrored). In a sine and the other sources that change with time the limit holds in both directions, because they drive their current to and fro; a source without a limit stays the ideal one, which also takes current. `IsLimiting` and `IsBlocked` say which it is now |
| `SineSource(amplitude, frequency, offset = 0, phase = 0)` | `offset + amplitude * sin(2 pi f t + phase)` |
| `SquareSource(high, frequency, low = 0, duty = 0.5)` | high for `duty` of every period |
| `TriangleSource(amplitude, frequency, offset = 0, phase = 0, sawtooth = false)` | a triangle or a sawtooth between offset - amplitude and offset + amplitude |
| `NoiseSource(amplitude = 5V, offset = 0)` | a new random voltage every step |
| `SweepSource(amplitude = 5V, minFrequency = 20Hz, maxFrequency = 4kHz, sweepTime = 0.1s, logarithmic = false, bidirectional = true)` | a sine whose frequency sweeps up (and down again) |
| `FunctionSource(t => volts)` | any function of the time (seconds); it is computed in fire every step |
| `CurrentSource(i)` | drives `i` from `A` through itself to `B`; `Level` |
| `Switch(closed = false, bounce = 0)` | `Closed`, `Toggle()`; closed it is a wire (1 µOhm), open it is not there. With `bounce` (a time, 5 ms for a common push button) the contact is thrown back three times within it whenever the switch is moved, as a real one is - the same way in every run |
| `Ground()` | ties its port `G` to ground |
| `Switch2(position = 0, throws = 2, centerOff = false)` | ports `Common`, `Throw(i)`; `Position`, `Toggle()`; a center-off switch has a middle position that connects nothing |
| `AnalogSwitch(threshold = 2.5V, inverting = false, onResistance = 20, offResistance = 10G)` | ports `A`, `B`, `Control` (takes no current); `IsOn`. `AnalogSwitch2(threshold, ...)`: `Common` on `NormallyOpen` above the threshold, on `NormallyClosed` below |
| `Lamp(nominalPower = 100W, nominalVoltage = 120V, warmTime = 0.4s, coolTime = 0.4s)` | the filament heats with the power it takes, its resistance grows with the temperature (cold about a twentieth); `Temperature` (K), `Brightness` |
| `Fuse(resistance = 61.3mOhm, i2t = 6.73)` | blows when the heat i²t of its current reaches `i2t` (it gives it off in 3 s); `Blown`, `Heat`, `Repair()` |
| `Memristor(onResistance = 100, offResistance = 16k, width = 10nm, mobility = 1e-10)` | HP's model: the resistance moves between the two with the charge through it; `Resistance` |
| `SparkGap(breakdown = 1kV, holdCurrent = 1mA, onResistance = 1k, offResistance = 1G)` | fires above `breakdown`, goes out below `holdCurrent`; `IsOn` |
| `LightResistor(lux = 100, resistance10 = 10k, gamma = 0.7)` | an LDR: `resistance10` at 10 lux, falling as lux^-gamma; `Lux` |
| `Thermistor(temperature = 25, resistance25 = 10k, beta = 3950)` | an NTC at `Temperature` (°C) |
| `TransmissionLine(impedance = 75, delay = 1us)` | ports `A1`, `B1` (one end), `A2`, `B2` (the other); a lossless line: a wave arrives after `delay`, an unmatched end reflects it |
| `Potentiometer(r, position = 0.5, taper = "linear")` | ports `A`, `B`, `Wiper`; `Resistance`, `Position` (0 at `A`, 1 at `B`), `Taper`: `log` has a tenth of its resistance at the middle (a volume knob), `antilog` nine tenths |
| `Transformer(inductance = 4H, ratio = 1, coupling = 0.999)` | ports `P1`, `P2` (primary), `S1`, `S2` (secondary); two coupled inductors, the secondary has `ratio`² times the inductance of the primary; `SecondaryCurrent` |
| `Motor(voltage = 6V, speed = 6000, stallCurrent = 0.8A, idleCurrent = 40mA, startTime = 0.15s, inductance = 1mH)` | a DC motor or a fan, with the data of its data sheet: at `voltage` it turns with `speed` (rpm) and takes `idleCurrent`, held it takes `stallCurrent`, and in `startTime` it has 63 % of its speed. It makes a voltage of its own that grows with the speed: switched off it runs out as a generator. `Speed` (rpm, negative the other way round), `Load` (0 to 0.95: the share of the speed a load takes away), `Held` |

Every two-terminal part has `Voltage` (from `A` to `B`), `Current` (from `A` through the part to `B`) and `PowerRaw()`.

## Semiconductors, op amps and logic

These parts are not linear: every step solves the circuit with Newton's method in the kernel (the junction voltages limited like SPICE does, the
factorization run again with the same list of operations each iteration). A step whose Newton's method does not converge (a negative resistance
such as the one of a UJT at its peak point, a tunnel diode, a diac) is done again from its start in steps of half the time step - halved again
where one does not converge, down to 1/64, and doubled again after one that did. Scopes and recordings keep the time step of the circuit; a circuit
with a transmission line keeps its steps (the line needs whole steps).

Each step starts Newton's method from where the two steps before point to (the voltages extrapolated); after the first iteration the parts that are not
linear are linearized again at the solution, and when their currents are those their old linearization predicted (within 1e-4 and 1 nA, the device check
of SPICE) the step is done - while the voltages move smoothly (sound) most steps need one factorization instead of two. `PlanInfo(10)` counts them.

| Part | Ports | |
|---|---|---|
| `Diode(model = "diode")` | `A` anode, `B` cathode | the Shockley equation with emission coefficient and breakdown |
| `Zener(voltage = 5.6V)` | `A`, `B` | a diode that conducts backwards above `voltage` |
| `Led(color = "red", ratedCurrent = 20mA)` | `A`, `B` | `Brightness` (0 to 1 at the rated current), `IsOn`; `Glow`: the brightness as an eye sees it, averaged over 30 ms (on a PWM signal it follows the duty, not the pulses), `MeanCurrent()`, `Load` (the mean current over the rated one); `Flickers`: its current changes again and again within that time, so that only `Glow` says how bright it looks |
| `Transistor(model = "npn")` | `C`, `B`, `E` | bipolar (Ebers-Moll): `CollectorCurrent`, `BaseCurrent`, `EmitterCurrent` |
| `Mosfet(model = "nmos")` | `D`, `G`, `S` | level 1 (Shichman-Hodges), drain and source swap when the voltage turns: `DrainCurrent` |
| `OpAmp(model = "opamp")` | `Plus`, `Minus`, `Out` | gain * (plus - minus), limited smoothly to the output range of the model, through its output resistance |
| `Gate(kind, inputs = 2, supply = 5V)` | `In(i)`, `Out` | `"AND"`, `"OR"`, `"XOR"`, `"NAND"`, `"NOR"`, `"XNOR"`, `"NOT"`, `"BUFFER"`; `State` |
| `FlipFlop(supply = 5V)` | `D`, `Clock`, `Q`, `NotQ` | takes D on the rising edge of the clock |
| `LogicInput(high = false, supply = 5V)` | `A`, `B` | a source of 0 V or `supply`: `High`, `Toggle()` |
| `Comparator(supply = 5V)` | `Plus`, `Minus`, `Out` | high while Plus is above Minus (analog inputs, logic output) |
| `SRLatch(supply = 5V, withReset = false)` | `S`, `R`, `Q`, `NotQ`, `Reset` | S sets, R clears (R wins), Reset low clears |
| `JKFlipFlop(supply = 5V, fallingEdge = false, withReset = false)` | `J`, `Clock`, `K`, `Q`, `NotQ`, `Reset` | on the clock edge: J sets, K clears, both toggle; Reset high clears |
| `SchmittTrigger(lower = 1.66V, upper = 3.33V, supply = 5V, inverting = false)` | `In`, `Out` | goes high above `upper` and low again below `lower` (or the other way round when inverting) |
| `Jfet(pChannel = false, threshold = -4V, beta = 1.25m)` | `D`, `G`, `S` | a depletion MOSFET with the gate junction (Falstad's JFET); `DrainCurrent` |
| `Darlington(model = "npn")` | `C`, `B`, `E` | two transistors of the model, the first one's emitter on the second one's base |
| `Thyristor(triggerCurrent = 10mA, holdingCurrent = 8.2mA, gateResistance = 50)` | `Anode`, `Gate`, `Cathode` | fires when the gate current reaches `triggerCurrent`, conducts (a diode drop) until the current falls below `holdingCurrent`; `IsOn` |
| `Triac(triggerCurrent = 10mA, holdingCurrent = 8.2mA, gateResistance = 100)` | `MT1`, `MT2`, `Gate` | the same in both directions, the gate against MT1 |
| `Diac(breakdown = 30V, holdCurrent = 10mA, onResistance = 500, offResistance = 100M)` | `A`, `B` | conducts both ways above `breakdown` until the current falls below `holdCurrent` |
| `Varactor(capacitance = 4pF)` | `A`, `B` | a diode whose junction capacitance falls with the reverse voltage |
| `TunnelDiode()` | `A`, `B` | Falstad's model: 4.7 mA at 0.1 V, a valley near 0.37 V (negative resistance between) |
| `Unijunction()` | `E`, `B1`, `B2` | Falstad's 2N2646: the emitter diode, its current makes the lower base region conduct (relaxation oscillators) |
| `Triode(model = "12AX7", parameters = "")` | `Plate`, `Grid`, `Cathode` | a vacuum triode, see [Vacuum tubes](#vacuum-tubes) |
| `Pentode(model = "EL34", parameters = "")` | `Plate`, `Screen`, `Grid`, `Cathode` | a pentode or beam tetrode |
| `VacuumDiode(model = "EZ81", parameters = "")` | `Plate`, `Cathode` | a vacuum rectifier or signal diode |
| `VCVS(gain = 1)`, `VCCS(gain = 1mS)` | `A`, `B`, `InPlus`, `InMinus` | V(A) - V(B) = gain · (V(InPlus) - V(InMinus)); or that many amperes from A through the source to B |
| `CCCS(gain = 1)`, `CCVS(gain = 1kOhm)` | `A`, `B`, `InPlus`, `InMinus` | controlled by the current from InPlus to InMinus (a short between them) |
| `CurrentConveyor(gain = 1)` | `X`, `Y`, `Z` | CCII: X follows Y (Y takes no current), the current into Z is `gain` (+1 or -1) times the current into X |
| `Ota(positive = 9V, negative = -9V)` | `InPlus`, `InMinus`, `Bias`, `Iabc`, `Out` | Falstad's transistor OTA (LM13700 style): output current about Iabc / (2 Vt) · (V+ - V-) |
| `Optocoupler(ctr = 1)` | `Anode`, `Cathode`, `Collector`, `Emitter` | an LED whose current drives a phototransistor (collector current about `ctr` times the LED current) |

The logic parts read their inputs after every step (high above half the supply) and drive their outputs in the next one through a small resistance
(10 Ohm), like the gates of Falstad's simulator: a gate delays by one time step.

```fire
#import "circuits"

var c = new Circuits.Circuit()
any vcc = c.Add(new Circuits.VoltageSource(5V))
any rb = c.Add(new Circuits.Resistor(10kOhm))
any led = c.Add(new Circuits.Led("green"))
any rc = c.Add(new Circuits.Resistor(220))
any q = c.Add(new Circuits.Transistor("2N3904"))
vcc.A.Connect(rb.A)
rb.B.Connect(q.B)
vcc.A.Connect(rc.A)
rc.B.Connect(led.A)
led.B.Connect(q.C)
q.E.Connect(c.Ground)
vcc.B.Connect(c.Ground)
c.Step()
print(led.IsOn)                     // True: the transistor switches the LED on
```

### Models

A semiconductor or op amp takes a **model** - the numbers of a kind of part, like a `.model` line of SPICE: a name of the library or a
`Circuits.Model`. `Circuits.Models.Names(kind)` lists them, `Circuits.Models.Add(model)` adds one of your own.

| Kind | Numbers (p0, p1, p2, p3) | In the library |
|---|---|---|
| `"D"` | IS, N, BV, IBV | `diode`, `1N4148`, `1N4001`, `1N5817`, `zener`, `1N4733` (5.1 V), `1N4742` (12 V), `led`/`red`, `yellow`, `green`, `blue`, `white` |
| `"NPN"`, `"PNP"` | IS, BF, BR | `npn`, `pnp`, `2N3904`, `2N3906`, `BC547`, `BC557`, `2N2222` |
| `"NMOS"`, `"PMOS"` | VTO, KP, LAMBDA | `nmos`, `pmos`, `2N7000`, `BS250`, `IRF540`, `IRF9540` |
| `"OPAMP"` | GAIN, VMIN, VMAX, ROUT | `opamp` (+-15 V), `LM358` (0 to 3.5 V), `TL072`, `LM741` |

```fire
#import "circuits"

Circuits.Models.Add(new Circuits.Model("BAT54", "D", 0.0000002, 1.0, 30.0))
var d = new Circuits.Diode("BAT54")
var fast = Circuits.Models.Get("1N4148").With("1N4148-hot", 0, 0.000000005)   // a copy with another IS
print(Circuits.Models.Names("NPN").Count)
```

### Parts given by a formula

`Formula(formula, parameters)` is a part with two terminals whose current (from A through the part to B) is a formula of `V` = V(A) - V(B);
`Formula3(formula1, formula2, parameters)` has three terminals X, Y, Ref with the currents into X and Y as formulas of `V1` = V(X) - V(Ref) and
`V2` = V(Y) - V(Ref). The kernel compiles a formula once and derives it by itself (dual numbers): it runs as fast as a part of the package, the same
in the virtual machine and in a native build.

| In a formula | |
|---|---|
| names | the parameters (`"Is=1e-12 n=1.5"`, also with prefixes: `"R=4.7k"`), `V` or `V1`/`V2`, `t` (the time), `Vt` (thermal voltage), `pi`, `e` |
| operators | `+ - * / ^` (power, right-associative), parentheses |
| functions | `exp`, `log`, `sqrt`, `abs`, `sin`, `cos`, `tanh`, `atan`, `min`, `max`, `pow`, `if(c, a, b)` (a when c > 0), `limit(x, lo, hi)` |

```fire
#import "circuits"

var c = new Circuits.Circuit()
any source = c.Add(new Circuits.VoltageSource(5V))
any r = c.Add(new Circuits.Resistor(1kOhm))
any diode = c.Add(new Circuits.Formula("Is*(exp(V/(n*Vt))-1)", "Is=1e-14 n=1"))
source.A.Connect(r.A)
r.B.Connect(diode.A)
diode.B.Connect(c.Ground)
source.B.Connect(c.Ground)
c.Step()
print(diode.VoltageRaw())          // 0.693 - the same as Circuits.Diode()
diode.Set("n=2")                   // other parameters: the circuit compiles again
```

A formula can also be a **model**: `Circuits.Model.Formula(name, current, parameters)` and `Circuits.Model.Formula3(...)`, kind `"FORMULA"` and
`"FORMULA3"`. `new Circuits.Formula("tunnel", "Ip=8m")` takes the model and changes some of its parameters; `model.Evaluate(v1)` gives the value
of its formula, to look at its curve. The library has `tunnel` (a tunnel diode with its negative resistance), `varistor` and `lamp` (a filament
that grows hotter with its voltage).

A mistake in a formula is an `ArgumentException` when the part is made: `')' expected after the arguments of exp (at 19 of '...')`.

### Vacuum tubes

Triodes and pentodes follow Norman Koren's models (as in SPICE), vacuum diodes the law of Child and Langmuir (`Ip = k * Vpk^1.5`); the kernel simulates
them like the semiconductors, with the capacitances between their electrodes. A tube takes a model of the library or a `Model` of its kind, and parameters
of its own that change some of the model's (`"kg1=1100"`, also with prefixes: `"ccg=2.3p"`):

| kind | models | parameters |
|---|---|---|
| `TRIODE` (`Triode`) | 12AX7, 12AT7, 12AU7, 6DJ8, 300B; `falstad` (the simpler tube of Falstad's simulator: `mu`, `kg1`) | `mu ex kg1 kp kvb rgi`, capacitances `ccg cgp ccp` |
| `PENTODE` (`Pentode`) | EL34, 6L6GC, KT88, EL84, 6V6 (the suppressor grid is joined to the cathode) | `mu ex kg1 kg2 kp kvb rgi`, capacitances `cin cgp cout` |
| `VDIODE` (`VacuumDiode`) | 5Y3, 5AR4, EZ81 (rectifiers), 6AL5 (signal diode) | `k ex`, capacitance `cpk` |

Triode: `E1 = Vpk/kp * ln(1 + exp(kp * (1/mu + Vgk/sqrt(kvb + Vpk^2))))`, `Ip = 2 * E1^ex / kg1`. Pentode: `E1 = Vg2k/kp * ln(1 + exp(kp * (1/mu +
Vg1k/Vg2k)))`, `Ip = 2 * E1^ex / kg1 * atan(Vpk/kvb)`, the screen current `(Vg1k + Vg2k/mu)^ex / kg2`. A positive grid draws current through `rgi`.
A 12AX7 with 100 kOhm on the plate at 250 V and 1.5 kOhm on the cathode sits at 170 V and 0.8 mA; an EL34 at 250 V with -13.5 V on the grid draws 97 mA.
The heater is not simulated. `Circuits.Model.Tube(name, kind, parameters)` makes a model of your own (`Circuits.Models.Add` puts it into the library).

```fire
#import "circuits"

var c = new Circuits.Circuit()
any t = c.Add(new Circuits.Triode("12AT7"))
any p = c.Add(new Circuits.Pentode("EL84", "kg1=650"))
Circuits.Models.Add(Circuits.Model.Tube("my6SN7", "TRIODE", "mu=20 ex=1.4 kg1=1260 kp=50 kvb=300 rgi=2000"))
print(t.PlateCurrent)
```

In the schematic the tubes are in the category **Tubes**: `VacuumDiode` (plate at the first point), `Triode` (grid at the first point, plate 4 units to the
side of the second, cathode on the other side) and `Pentode` (as a triode, the screen grid 4 units beyond the second point); each with `model` (a list of
the library) and `parameters` (text, as above).

### Capacitances

The models also carry the capacitances of the parts, by name (`model.Set("CJO", 4pF)`, `model.Param("CJO")`):

| Kind | Numbers | |
|---|---|---|
| `"D"` | `CJO`, `VJ`, `M`, `TT` | the depletion capacitance of the junction (SPICE, FC = 0.5) and the diffusion charge TT * current: the reverse recovery |
| `"NPN"`, `"PNP"` | `CJE`, `CJC`, `VJ`, `M`, `TF`, `TR` | base-emitter and base-collector junction; TF the forward, TR the reverse transit time (the storage time when a saturated transistor turns off) |
| `"NMOS"`, `"PMOS"` | `CGS`, `CGD` | gate-source and gate-drain (linear) |

The parts of the library have the values of their SPICE models (a 1N4001 recovers in about 3 µs, a 1N4148 in about 10 ns, a 2N3904 in saturation
needs about half a microsecond to turn off). The charges are integrated with backward Euler: a stored charge leaves without ringing. An effect shorter
than the time step is not seen - a 1N4148 needs a step of a few nanoseconds to show its recovery.

The models of the library are approximations from the data sheets and the usual SPICE models, good for the behaviour of a circuit - not for the
details of a data sheet (no temperature).

## Circuits

| | |
|---|---|
| `new Circuits.Circuit(name)` | an empty circuit |
| `Add(part)` | the part (or a nested circuit) belongs to the circuit from now on; returns it |
| `AddPort(name)` | a port of the circuit itself: the circuit can be used as a part of a larger one |
| `TimeStep` | the step of the simulation (default `10us`) |
| `Step()`, `Run(duration)` | one step; steps for `duration` (`Run(20ms)`) |
| `Time`, `Reset()` | the time of the simulation; back to time 0 (the parts take their initial state) |
| `Parts()` | the parts and nested circuits |
| `IsCompiled` | is there a plan for the circuit as it is now? |
| `PlanInfo(what)` | numbers of the plan: 0 unknowns, 1 entries of the factorized matrix, 2 update operations of a factorization, 3 capacitors and inductors, 4 sources, 5 parts that step in fire, 6 parts that are not linear, 7 Newton iterations, 8 steps that did not converge (also at 1/64), 9 steps done again in smaller steps, 10 steps that ended after one iteration |

A nested circuit is a part: give it ports with `AddPort`, connect them inside, and connect them outside like the ports of any part. Stepping a nested circuit steps the
outermost one.

```fire
var outer = new Circuits.Circuit("outer")
any divider = outer.Add(new Circuits.Circuit("divider"))
any input = divider.AddPort("in")
any output = divider.AddPort("out")
any ra = divider.Add(new Circuits.Resistor(1kOhm))
any rb = divider.Add(new Circuits.Resistor(1kOhm))
input.Connect(ra.A)
ra.B.Connect(rb.A)
rb.B.Connect(divider.Ground)
output.Connect(ra.B)
any battery = outer.Add(new Circuits.VoltageSource(10V))
battery.A.Connect(input)
battery.B.Connect(outer.Ground)
outer.Step()
print(output.Voltage)           // 5V
```

Changing a value (`r.Resistance = 2kOhm`), switching, connecting or adding parts makes the circuit compile again on the next step; the capacitors keep their charge,
the inductors their current, flip-flops and counters what they hold (until `Reset()`) and the scopes their samples. The level of a source (`Level`, `Amplitude`, `Frequency`) changes without a new plan.

## Parameters and subcircuits

A circuit can have **parameters**: `Parameter("R", 2kOhm)` sets one (in SI numbers), `Get("R")` reads it, `Value("1/(2*pi*R*C)")` computes an
expression of them (with the functions of formulas). A nested circuit sees the parameters of the circuits around it, unless it has its own of the
same name. `Bind(c => ...)` runs now and every time a parameter changes - it sets the parts from the parameters:

```fire
#import "circuits"

class LowPass : Circuits.Circuit {
    construct(defined float r : any, defined float cap : any) : base("lowpass") {
        this.Parameter("R", r)
        this.Parameter("C", cap)
        any input = this.AddPort("in")
        any output = this.AddPort("out")
        any res = this.Add(new Circuits.Resistor(1))
        any c = this.Add(new Circuits.Capacitor(1))
        input.Connect(res.A)
        res.B.Connect(c.A)
        c.B.Connect(this.Ground)
        output.Connect(res.B)
        this.Bind(func (Circuits.Circuit p) on res => { Resistance = p.Get("R") })   // (bound to the part: a capture would be a copy)
        this.Bind(func (Circuits.Circuit p) on c => { Capacitance = p.Get("C") })
    }
    public float Cutoff() { return this.Value("1/(2*pi*R*C)") }
}
var filter = new LowPass(1kOhm, 1uF)
print(Math.Round(filter.Cutoff()))     // 159
filter.Parameter("R", 2kOhm)           // the resistor follows
print(Math.Round(filter.Cutoff()))     // 80
```

### ICs

ICs are circuits of the package made of its parts - subcircuits to use like any part:

| IC | Ports | |
|---|---|---|
| `Timer555(supply = 5V, vccPin = false)` | `Trigger`, `Threshold`, `Discharge`, `Output`, `Control`, `Reset` (`Vcc`) | divider, two comparators, SR latch, discharge transistor; powered inside at `supply`, or with `vccPin` at the port `Vcc` (the output swings up to it) |
| `Counter(bits = 4, supply = 5V)` | `Clock`, `Q(i)` | a ripple counter of D flip-flops; `Count` |
| `Crystal(seriesCapacitance = 0.1pF, parallelCapacitance = 28.7pF, inductance = 2.5mH, resistance = 6.4)` | `A`, `B` | a quartz: series R-L-C with the holder's capacitance in parallel (about 10 MHz) |
| `Relay(inductance = 0.2H, coilResistance = 20, onCurrent = 20mA, offCurrent = 15mA, onResistance = 0.05)` | `Coil1`, `Coil2`, `Common`, `NormallyClosed`, `NormallyOpen` | a coil (inductor and resistor) and a changeover contact: it pulls in when the coil current reaches `onCurrent` and drops out below `offCurrent`; `Energized`, `CoilCurrent` |

The logic chips of Falstad's simulator run inside the kernel as one part each (`Circuits.Chip`): every time step the chip reads its inputs
(high above half of `supply`), works out its outputs and drives them through 10 Ohm, like the gates. Their ports are named as the pins in Falstad's chip
layout (`D0`, `Q0`, `Clock`, ...), the state survives a recompile of the circuit:

| Chip | |
|---|---|
| `TFlipFlop(supply = 5V, withReset = false, withSet = false)` | a high T toggles Q on the rising clock edge; `State` |
| `Latch(bits = 4, supply = 5V, levelTriggered = false, withReset = false, withSet = false, resetActiveLow = false)` | D0.. go to Q0.. on the rising edge of Load (while it is high with `levelTriggered`); `Number` |
| `RingCounter(bits = 10, supply = 5V, clockInhibit = true, resetActiveHigh = false)` | like a 4017: one of Q0.. is high, the next on every clock edge; `Count` |
| `Multiplexer(selectBits = 2, supply = 5V, invertedOutput = false, strobe = false)` | Q is the input I(S) |
| `Demultiplexer(selectBits = 2, supply = 5V, invertedOutputs = false)` | the input goes to Q(S) |
| `HalfAdder(supply = 5V)`, `FullAdder(bits = 1, supply = 5V)` | S = A + B (+ Cin), C the carry; `Number` |
| `SipoShift(bits = 8, supply = 5V)`, `PisoShift(bits = 8, supply = 5V, serialIn = false)` | shift registers, serial in/parallel out and parallel in/serial out |
| `Adc(bits = 8, supply = 5V)`, `Dac(bits = 8, supply = 5V)` | D = (2^bits - 1) In / V+ (rounded down), O = V+ D / (2^bits - 1) |
| `SevenSegmentDecoder(supply = 5V, blankInput = false, blankOnF = false)` | the segments a..g of the hex digit I3..I0 |
| `SevenSegment(point = false, supply = 5V)` | a display: segment lit while its pin is high, draws no current; `Digit` |
| `LedDisplay(point = false, anode = false, color = "red", ratedCurrent = 10mA)` | the same made of LEDs with a common cathode (or anode), so it needs resistors and can be multiplexed; `Segment(i)` the LED of a segment (0 is a, 7 the point), `Common` its shared pin, `Digit` what the eye sees |
| `Monostable(time = 10ms, retriggerable = false, invertTrigger = false, supply = 5V)` | an edge at the input makes Q high for `time` |
| `PhaseComparator(supply = 5V)` | like the type II of a 4046: an edge at I1 drives O high, one at I2 low, after both O is open |
| `Vco(supply = 5V)` | like the VCO of a 4046: the frequency grows with Vi, set by the capacitor between C1/C2 and the resistors at R1/R2 |
| `TriState(supply = 5V, onResistance = 0.1, offResistance = 10 GOhm, offGroundResistance = 0)` | Out follows In while Control is high, else it is open |
| `Keypad(layout = "4x4", bounce = 0)` | ports `Row(i)`, `Column(i)`; a push button at every crossing, `4x3` has no A to D. `Pressed` says which keys are held (`""`, `"5"`, `"1A"`), `Keys` which there are. Three keys at the corners of a rectangle connect the fourth, as without diodes |
| `Servo(minPulse = 1ms, maxPulse = 2ms, range = 180, turnTime = 0.1s)` | ports `Signal`, `Plus`, `Minus`; the length of the pulses is the angle, 60 degrees take `turnTime` at 5 V. `Angle`, `Target`, `Pulse`, `IsTurning`. It works above 3.5 V, a signal of 3.3 V is enough |
| `TextDisplay(size = "16x2", pins = "4bit", address = 0x27)` | a text display with an HD44780: `VCC`, `GND`, `RS`, `RW`, `E` and `D4` to `D7` (`8bit`: `D0` to `D7`), or `i2c`: only the supply, and at `address` on the simulated I2C bus the usual expander. `Row(i)` and `Text` tell what stands on it, `Glyph(code, row)` the program's own characters, `IsOn`, `HasPower`, `Light`, `CursorAt(row, column)`. Not there: reading and the busy flag (it is never busy), the contrast, the Japanese characters |
| `GraphicDisplay(size = "128x64", pins = "i2c", address = 0x3C)` | a display of dots with an SSD1306: `VCC`, `GND`, and with `4wire` also `SCK`, `SDA`, `RES`, `DC`, `CS`; `i2c`: only the supply, and at `address` on the simulated I2C bus. It understands the commands and addressing modes of the data sheet, also the picture that moves by itself (0x26 to 0x2F, 0xA3; 0x2E puts the lines back in their order, the columns stay where they are). `Picture(buffer)` gives the lit dots (rows from the top, bit 7 on the left), `LitDots()` how many, `IsOn`, `HasPower`, `Contrast`. Like the usual modules it stays dark until the program has switched on the charge pump (0x8D, 0x14): `LacksPump`. Not there: scrolling by itself (the commands are taken in), reading |
| `LedMatrix(modules = 1, pins = "3wire")` | 8 x 8 LEDs with a MAX7219, up to 8 in a row: `VCC`, `GND`, `DIN`, `CS`, `CLK`, `DOUT`; `spi`: only the supply, and at the simulated SPI device. The first module of the chain, the one at `DIN`, is on the right. `Register(module, number)`, `Brightness(module)`, `Picture`, `LitDots()` |
| `Stepper(wires = "4wires", steps = 200, voltage = 5V, resistance = 50, inductance = 20mH, rate = 500)` | a stepper motor: `4wires` (`A+`, `A-`, `B+`, `B-`), `5wires` (`COM`, `A` to `D`) or `board`, with a ULN2003 (`IN1` to `IN4`, `+`, `-`). The shaft goes to where the currents of the windings pull it, half steps too, at most `rate` steps a second: driven faster it loses steps. `Position` in steps, `Angle`, `Force`, `IsTurning`, `WindingCurrent(i)` |
| `RotaryEncoder(module = false, detents = 20, edge = 5ms, bounce = 0)` | a rotary encoder with a push button: `A`, `C`, `B`, `S1`, `S2`, or as a `module` (KY-040) `CLK`, `DT`, `SW`, `+`, `GND` with its pull-ups. From one rest to the next the contacts change four times, `edge` apart; to the right A closes first. `Position` (setting it turns the knob there), `Turn(rests)`, `Place(rest)` without turning, `Pressed` |
| `DipSwitch(count = 4, bounce = 0)` | up to 12 switches in one housing, `A(i)` to `B(i)`; `Closed` (`"1010"`, the first switch first) |
| `RgbLed(anode = false, ratedCurrent = 20mA)` | three LEDs in one housing: `R`, `G`, `B`, `COM`; `Part(i)` one of them |
| `LedBar(count = 10, color = "red", ratedCurrent = 20mA)` | up to 12 LEDs in a row, `A(i)` to `K(i)`; `Part(i)` one of them |

A full adder of 4 bits gives 9 + 7 + 1 = 17, an ADC of 8 bits reads 3.3 V at 5 V as 168, and a PLL of the VCO, the phase comparator and an RC filter locks onto
60 Hz.

A 555 as an astable multivibrator with RA = 1 kOhm, RB = 10 kOhm and C = 100 nF runs at 666 Hz (the formula 1.44 / ((RA + 2 RB) C) gives 686 Hz:
the comparators react one time step late and the discharge transistor has a resistance), the capacitor swings between 1/3 and 2/3 of the supply.

## Sound through a circuit

`AudioInput(amplitude = 1V, device = "", rate = 44100Hz)` is the input of sound: a voltage source that `ProcessAudio` drives with the samples (full scale is `amplitude`) -
or, with a `device` ("default", "sim", a name of `Audio.Board.Inputs()`), what that sound device records. `AudioOutput(device = "default", fullScale = 1V, rate = 44100Hz)` is a
loudspeaker: the voltage between its pins plays on the device (to the circuit it is 1 MOhm; a fourth argument is another `resistance`, 8 Ohm for a real one). `Buzzer(active = true, voltage = 5V, frequency = 2.3kHz, device = "default")` makes its own tone while it has voltage; a passive one is a piezo of 20 nF that sounds as it is driven. `Muted` silences each of them without changing the circuit. Both open their device when the circuit is compiled and hand the sound over in the
kernel (see "Sound devices" below); a device that cannot be opened leaves the circuit running without sound and says why in `DeviceError`.
`circuit.ProcessAudio(sound, input, output, reference = undefined, outputScale = amplitude, oversample = 4)` sends an `Audio.Sound` of
`#import "audio"` (or any object with Data, Offset, Frames, Channels and Rate) through the circuit and returns the samples at `output` - mono,
16 bit, full scale at `outputScale`. The time step becomes 1 / (rate * oversample); the kernel does the whole sound in one call (a circuit with
parts in fire goes step by step). `Clipped` says how many samples were louder than full scale. `ProcessSamples(input, output, data, offset,
frames, channels, rate, ...)` takes raw 16 bit samples; the circuit keeps its state, so a long sound - or a stream - can go through in pieces.

```fire
#import "circuits"
#import "audio"

var tone = Audio.Sound.Tone(1000, 100, Audio.Wave.Sine, 100, 22050)        // or Audio.Sound.FromWav(bytes of a .wav file)
var c = new Circuits.Circuit()
any input = c.Add(new Circuits.AudioInput(3V))
any r = c.Add(new Circuits.Resistor(1kOhm))
any d1 = c.Add(new Circuits.Diode("1N4148"))
any d2 = c.Add(new Circuits.Diode("1N4148"))
input.A.Connect(r.A)
input.B.Connect(c.Ground)
r.B.Connect(d1.A)
d1.B.Connect(c.Ground)
d2.A.Connect(c.Ground)
d2.B.Connect(r.B)
var samples = c.ProcessAudio(tone, input!Circuits.AudioInput, r.B!Circuits.Port, undefined, 1V)   // a diode clipper: distortion
var result = new Audio.Sound(tone.Rate, 1, samples)
print(result.ToWav().length)                                  // the bytes of a .wav file (write them with #import "filesystem")
// result.Open().Play(result) plays it on the sound device
```

`Audio.Sound.ToWav()` (in `#import "audio"`) gives the bytes of a WAV file of a sound.

## Instruments

**`Scope(circuit, capacity = 100000, rolling = false)`** records every step of the circuit (it stops when `capacity` samples are there; a `rolling` scope
drops the older half then and goes on - the scopes of a schematic roll with 8192 samples):

| | |
|---|---|
| `Voltage(name, port, reference = undefined)` | a channel for the voltage of a port (against ground or `reference`) |
| `Current(name, part)` | a channel for the current through a part |
| `Times()`, `Samples(name)` | the recorded times (seconds) and samples (volts, amperes) as `float[]` |
| `Last(name)`, `Count`, `Clear()` | the last sample, the number of samples, start again |
| `Trace(name, columns, span = 0, trigger = 0, level = 0, times = "")` | a channel over `columns` columns of a screen, computed natively: the last samples, or `span` seconds - from the latest crossing of `level` (`trigger` 1 rising, 2 falling); `times` multiplies another channel in (power); `[first column with data, values...]` |
| `Traces(a, b, columns, span = 0, trigger = 0, level = 0, source = "")` | two channels over the same time, triggered by one of them (`source`, else `a`): `[first column with data, values of a..., values of b...]` |
| `Pairs(x, y, count = 2000)` | the last pairs of two channels for an XY display: `[x0, y0, x1, y1, ...]` |
| `Stats(name, times = "", span = 0)` | measurements of a channel over what the scope holds - or over its last `span` seconds (the frequency is always that of all) -, computed natively: `[count, min, max, average, rms, frequency in Hz (0: none found), duration in s]`; average and rms over whole periods (between the first and the last rising crossing of the middle, with a hysteresis of a tenth of peak to peak) |
| `Spectrum(name, size = 512, fmax = 20kHz, span = 0)` | the spectrum of a channel, computed natively: `size` samples taken at the rate `2 * fmax` (fmax 0: the rate of the simulation), mean removed, Hann window; `[bin width in Hz, amplitude of bin 1, ..., of bin size/2]`; `span`: of each bin the largest value over all windows that ended within that time, for a picture that shall miss nothing since the one before |

**`Multimeter`**: `Multimeter.Volts(a, b = undefined)` (between two ports), `Multimeter.Amps(part)`, `Multimeter.Rms(samples)`. As a part, `Multimeter(mode = "dc")` measures between its pins
`A` (+) and `B` (COM): `Mode` is `dc`, `ac` (10 MOhm, up to 1000 V), `amps` (0.1 Ohm in series, up to 10 A) or `ohm` (drives 1 mA from at most 3 V, up to 10 MOhm). `Reading(scope)` is the value in `Unit` - undefined
beyond the range (`OL`), or, with `Live`, because the part it should measure has a voltage of its own. `ac` is the effective value without the DC part, so it needs a `Scope` with a channel `y` of its voltage.

**`Oscilloscope()`** is a part with the inputs `Channel1` and `Channel2` of 1 MOhm each against `Ground`; a `Scope` records it.

**`Fft`**: `Fft.Magnitudes(samples)` gives the amplitudes of the frequencies 0 to half the sample rate (the samples are padded with zeros to a power of two; bin `k`
is `k * sampleRate / n`). `Fft.Dominant(samples, sampleRate)` is the strongest frequency other than DC:

```fire
var lc = new Circuits.Circuit()
any l = lc.Add(new Circuits.Inductor(1mH))
any cap = lc.Add(new Circuits.Capacitor(1uF, 1V))
l.A.Connect(cap.A)
l.B.Connect(lc.Ground)
cap.B.Connect(lc.Ground)
lc.TimeStep = 1us
var scope = new Circuits.Scope(lc)
scope.Voltage("v", cap.A!Circuits.Port)
lc.Run(10ms)
print(Circuits.Fft.Dominant(scope.Samples("v"), 1MHz))   // about 5kHz
```

## Parts of your own

Derive from `Circuits.TwoTerminal` (or `Circuits.Part` with `AddPort`) and put the part into the equations with the methods of `Circuits.Solver`:

| Method of the part | When | Solver calls |
|---|---|---|
| `Stamp(solver)` | when the circuit is compiled | `Conductance(p, q, g)`, `VoltageBranch(k, plus, minus)` |
| `StampStep(solver)` | every step | `CurrentInto(p, amps)`, `BranchValue(k, volts)` |
| `Commit(solver)` | after every step | `BranchCurrent(k)`, `NodeVoltage(node)`; `solver.StepTime`, `solver.Dt` |
| `Branches()` | | the number of extra unknowns (1 for a voltage source; its index is `Branch`) |
| `Reset()`, `CurrentRaw()` | | back to time 0; the current of the part |

A part of your own steps in fire: while a circuit has one with `StampStep` or `Commit`, every step goes through fire (still with the solving in the kernel). A part
that only has `Stamp` - like the lamp below - costs nothing after the first step: the circuit notices that it has nothing to do in a step and lets the kernel run
alone again. The same holds for instruments of your own (any object with `Record(circuit)` given to `Attach`) and for scope channels of the current of such a part.

```fire
/// A lamp: a resistor that glows above 1 W.
class Lamp : Circuits.TwoTerminal {
    construct() : base("lamp") { }
    public override undefined Stamp(Circuits.Solver solver) { solver.Conductance(this.A, this.B, 1.0 / 50) }
    public override defined float CurrentRaw() { return this.VoltageRaw() / 50 }
    bool Glows() { return this.PowerRaw() > 1 }
}
```

## Parts in fire (`Attached`)

`Circuits.Attached` is a part made of fire code instead of a circuit: a **logical part** with pins. Every step it reads the voltages of its pins and drives the pins it
wants to, through `outputResistance` like the output of a chip. With it a program puts its own logic into a circuit - a controller, a sensor model, a part of a protocol -
and the parts at the simulated devices below are attached parts too.

| | |
|---|---|
| `Attached(name, supply = 5V, outputResistance = 10 Ohm)` | the base class; `AddPin(name)` adds a pin (an input until it is driven) |
| `Update(time)` | override it: called every step before the circuit is solved (`time` in seconds at the end of the step; the voltages are those of the step before) |
| `VoltsAt(pin)`, `IsHigh(pin)` | the voltage of a pin, and whether it is above half the supply |
| `Drive(pin, volts)`, `DriveHigh(pin, high)`, `Release(pin)` | drive a pin (0 V to the supply, or any voltage), or let go of it again; `IsDriven(pin)`, `CurrentAt(pin)` |
| `Pin(name or number)`, `PinCount`, `Supply` | |

```fire
#import "circuits"

/// A part in fire: drives its pin with a square wave of 1 kHz.
class Blinker : Circuits.Attached {
    construct() : base("blink") { this.AddPin("out") }
    public override undefined Update(float time) { this.DriveHigh(0, (Math.Floor(time * 2000)!int) % 2 == 0) }
}

var c = new Circuits.Circuit()
any b = c.Add(new Blinker())
any r = c.Add(new Circuits.Resistor(1kOhm))
b.Pin(0).Connect(r.A)
r.B.Connect(c.Ground)
c.Run(0.1ms)
print(r.A.Voltage)      // 4.95 V: 5 V through the 10 Ohm of the output
```

Changing the level of a driven pin costs nothing; starting or stopping to drive a pin compiles the circuit again after the step. A circuit with attached parts steps in
fire (see [Speed](#speed)).

## Parts at the simulated devices

The GPIO, I2C and SPI packages have a simulated device each (the chip `"sim"`, the bus `"sim"`, the device `"sim"`; [Devices](../devices/README.md)). These parts connect a circuit to
them: a program that uses the simulated devices - directly or through the device framework (`gpio:sim`, `i2c:sim`, `spi:sim`) - talks to the circuit, without a
change in the program when it later runs on the board.

| Part | Pins | |
|---|---|---|
| `GpioLine(line, supply = 3.3V, outputResistance = 25 Ohm)` | `P` | a line of the simulated GPIO chip: while the program has the line as an output, the pin drives the circuit with 0 V or the supply; otherwise the line follows the circuit (high above half the supply) - a button, a sensor, a signal for the program. The pull resistors of the program and those of the board (`Gpio.Sim.Pull`) are part of the circuit; an open drain only pulls low |
| `I2cAdc(address = 0x48, channels = 4, reference = 5V, bits = 8)` | `In(channel)` | an analog-to-digital converter on the simulated I2C bus: register k is the value of channel k (0 V is 0, `reference` the largest number); with more than 8 bits registers 2k (high byte) and 2k+1 (low byte) |
| `I2cDac(address = 0x60, channels = 1, reference = 5V)` | `Out(channel)` | a digital-to-analog converter: what the program writes into register k comes out as k / 255 of `reference` |
| `SpiShiftOut(supply = 5V)` | `Q(0..7)` | a shift register with outputs (like a 74HC595): the last byte the program sent over SPI |
| `SpiShiftIn(supply = 5V)` | `D(0..7)` | a shift register with inputs (like a 74HC165): the program reads the levels as the first byte of every transfer |
| `TextDisplay("16x2", "i2c", 0x27)` | `Vcc`, `Gnd` | a text display with its I2C expander (PCF8574): what the usual libraries send to the address (bit 0 RS, 1 RW, 2 E, 3 the light, 4 to 7 the data) |
| `GraphicDisplay("128x64", "i2c", 0x3C)` | `Vcc`, `Gnd` | a display of dots (SSD1306): a transfer begins with the control byte, 0x00 for commands, 0x40 for dots, as the usual libraries send it |
| `LedMatrix(1, "spi")` | `Vcc`, `Gnd` | 8 x 8 LEDs (MAX7219) at the SPI device: a transfer has two bytes for each module, the register and its value; they count when it ends |

```fire
#import "circuits"

var c = new Circuits.Circuit()
any line = c.Add(new Circuits.GpioLine(3))          // GPIO line 3 of the chip "sim"
any r = c.Add(new Circuits.Resistor(100))
any led = c.Add(new Circuits.Led("red"))
line.P.Connect(r.A)
r.B.Connect(led.A)
led.B.Connect(c.Ground)

var pin = new Gpio.Pin("sim", 3)                    // the program: an output
pin.Output(true)
c.Run(1ms)
print(led.IsOn)                                     // True
```

The schematic has them as elements too (the category Devices of the palette): `GpioLine` (`line`, `supply`), `I2cAdc` (`address` like `0x48`, `channels`,
`reference`, `bits`), `I2cDac`, `SpiShiftOut` and `SpiShiftIn`; `TextDisplay` and `GraphicDisplay` with `pins` = i2c and `LedMatrix` with `pins` = spi are of the category Display.

### Real time

`circuit.RealTime = true` lets the simulation keep pace with the clock - never faster than its `Speed`. `circuit.Speed` is the pace: simulated seconds per
second of the clock, 1 (the default) for real time, 0.01 for a hundred times slower (slow motion, to watch a circuit of 1 kHz), 10 for ten times faster (as far
as the computer keeps up); between 0.0001 and 1000. The `.biscuit` file keeps it (`"speed": "0.01"`, left out at 1). `circuit.AdvanceRealTime(budget = 20ms)` simulates the time since its last
call (the first call starts the clock), using at most `budget` of computing time; `circuit.RunRealTime(duration)` does that for `duration` of the clock and
returns. The circuit simulates with its own `TimeStep` as long as the computer keeps up. When it falls behind for a while, the step doubles (up to
`MaxTimeStep`, by default 64 times `TimeStep`); with time to spare it halves again. `CurrentTimeStep` is the step it uses now, `RealTimeShare` how much of real
time it manages at the chosen speed (1 = all of it, 0.5 = half of it). `TimeStep` and the saved file keep the step the circuit was given; `RealTime = false` goes back
to it. `RestartRealTime()` starts the clock anew after a pause, so the pause is not made up.

```fire
var c = new Circuits.Circuit()
c.TimeStep = 10us
c.MaxTimeStep = 200us
// ... the parts ...
c.RunRealTime(2s)
print(c.Time)                  // about 2 s, if the computer kept up
print(c.RealTimeShare)         // 1.0 if it did
```

A `UI.CircuitView` always simulates that way, at the speed of its circuit, and draws at most 30 times a second (in spark: the list of speeds in the tool
strip Simulation - faster, **Real time**, slow motion down to 1/10000; the choice is saved with the circuit, with undo). The corner shows the speed, how much of
it the simulation manages and the step it takes for that (`1/100 real time 100%  (step 10us)`; yellow below 99 %).

### Real time in a thread of the kernel

Where the platform has threads (the virtual machine, native programs for Linux, Windows and macOS), real time runs in a thread of the kernel: after the
first `AdvanceRealTime` the circuit simulates on by itself, at its `Speed`, and the program only *services* it with each further `AdvanceRealTime` (the
circuit view does that with every picture). So drawing and events of the program (or a long call it makes) do not hold the simulation up - sound stays
without gaps.

Parts written in fire (`StampStep`, `Commit`) do not run in the thread. Each service calls them with the voltages of now; what `StampStep` adds to the
circuit (`CurrentInto`, `BranchValue`) the thread keeps adding in every step until the next service - the simulation runs on with the last values until
new ones come. A part with `EveryStep = true` must take part in every step (a `FunctionSource` does): the circuit then steps in fire as before - exact,
but much slower. `Threaded = false` turns the thread off (AdvanceRealTime then simulates up to now itself, within its budget, with the coarser step
when the computer cannot keep up); `RunsInThread` tells whether it runs. `Step`, `Run`, `ProcessSamples`, a change of the circuit and
`RestartRealTime` (a pause) stop the thread; the next `AdvanceRealTime` starts it again where the circuit is. `RealTimeShare` is the share of the
wanted time the thread manages; when it falls behind by more than a quarter of a second, the rest is given up.

### Streams

`circuit.Output(plus, minus = ground, rate = 44100Hz)` returns a `Circuits.SignalStream`: a ring of samples (volts) that the circuit fills with the
voltage of `plus` against `minus` at every point k / rate of its grid - interpolated between the steps around it, also when a step was done again in
smaller steps, and whether the program steps the circuit (`Run`) or the thread of the kernel runs it. `circuit.Input(source, rate = 44100Hz)` returns
one that drives a voltage source (an `AudioInput`, or any voltage source of the package): the program writes samples, the source follows them,
interpolated; when one is missing the last one holds (`Missing` counts them). Streams outlive changes of the circuit; `CloseStream` ends one.

| | |
|---|---|
| `Write(float[] volts)`, `Read(max = -1)` | the raw samples (volts): as many as fit / up to `max` (all with -1) |
| `WritePcm(data, offset, frames, channels = 1, fullScale = 1V)`, `ReadPcm(data, offset, maxFrames, fullScale = 1V)` | 16 bit sound (little endian; channels are mixed); a full-scale sample is `fullScale` volts |
| `Count`, `Capacity`, `Rate`, `Lost`, `Missing`, `Clear()` | samples in it, the most it holds (default one second), samples per second, samples given up because nobody read them, samples missing for a source |

```fire fragment
var input = c.Input(guitar, 48kHz)
var output = c.Output(amp.Out, c.Ground, 48kHz)
input.Write(samples)          // volts
c.Run(0.1s)                   // or real time: the thread fills `output` on its own
var volts = output.Read()     // 4800 samples
```

### Sound devices

A stream can go to a sound device, or come from one, without the program in between - **the fast way**: the kernel hands the samples to the device itself (with the platform layer
of the package `audio`, [Sound](../audio/README.md)), also while the circuit runs in its thread.

```fire fragment
c.PlayTo(amp.Out)                                  // the voltage of amp.Out on the default device: 1 V is full scale
c.RecordFrom(guitar, "default", 0.5V)              // the microphone drives the source `guitar`: full scale is 0.5 V
c.AdvanceRealTime()                                // (or the circuit view) - the circuit runs on in its thread
```

`circuit.PlayTo(plus, minus = ground, device = "default", fullScale = 1V, rate = 44100Hz)` and `circuit.RecordFrom(source, device = "default", fullScale = 1V, rate = 44100Hz)` make the
stream and attach it; on a stream of `Output` or `Input` the same is `stream.PlayTo(device, fullScale = 1V, latency = 50ms)` and `stream.RecordFrom(device, fullScale, latency)`,
`StopDevice()` ends it. The names are those of `Audio.Output` and `Audio.Input` ("default", "pulse", "alsa:<pcm>", ...); `"sim"` is a simulated device of the kernel: it keeps what it
played (`stream.SimPlayed()`, volts) and records what the program gives it (`stream.SimInput(data)`, 16 bit mono). `Playing`, `Recording`, `FramesPlayed`, `FramesRecorded` tell
how it goes. Louder samples than full scale are clipped; a stereo input is mixed to one.

* **Latency.** An output starts when `latency` of sound is there and keeps about that much between the circuit and the speaker; more means fewer dropouts and later sound.
* **The clock of the sound card.** At speed 1 in the thread of the kernel, the device leads the way: the thread runs the circuit a little faster or slower, so that the sound in
  between stays at the latency (a sound card's clock is never quite that of the computer - without this an output would run dry, or overflow, after some minutes). At other speeds
  the sound plays at the pace of the circuit (slow motion is heard in pieces).
* **The program steps the circuit** (`Threaded = false`, parts that step with every step): `AdvanceRealTime` hands the sound over before and after it simulates; a program that
  steps with `Run` calls `Circuits.SignalStream.Pump()` now and then.

**The raw way** - when the program wants to see or change the sound - is a stream and the package `audio`: `Audio.Input.Read` gives bytes, `stream.WritePcm` puts them into
the circuit; `stream.ReadPcm` takes what the circuit made, `Audio.Output.Offer` plays it.

```fire fragment
var mic = new Audio.Input("default", 48000)
var spk = new Audio.Output("default", 48000)
var inS = c.Input(guitar, 48kHz)
var outS = c.Output(amp.Out, c.Ground, 48kHz)
var buf = new byte[4800]
while (running) {
    var n = mic.Read(buf)                          // what was recorded since
    inS.WritePcm(buf, 0, n / 2, 1, 0.5V)
    c.AdvanceRealTime()
    var m = outS.ReadPcm(buf, 0, 2400, 1V)         // what the circuit made (and do anything with it)
    spk.Write(buf, 0, m * 2)
    Sleep(10)
}
```

### A circuit that runs alongside the program

`circuit.RunAlongside(speed = 1.0, maxLag = 0.1s)` lets the circuit run **in real time** next to the program: every time the program uses one of the simulated devices,
the circuit is first simulated up to now. The program then sees the circuit as it would see the hardware - a pin it sets rises through an RC filter as fast as it would
on the board. A circuit that cannot keep up skips what it is behind by more than `maxLag`. `StopAlongside()` ends it, `IsAlongside` tells. A time step of 100 µs or
more keeps a circuit with attached parts in real time in the virtual machine (a step there takes some 20 to 50 µs).

```fire
var c = new Circuits.Circuit()
c.TimeStep = 100us
any out = c.Add(new Circuits.GpioLine(5))
any back = c.Add(new Circuits.GpioLine(6))
any r = c.Add(new Circuits.Resistor(10kOhm))
any cap = c.Add(new Circuits.Capacitor(1uF))
out.P.Connect(r.A)
r.B.Connect(cap.A)
cap.B.Connect(c.Ground)
cap.A.Connect(back.P)
c.RunAlongside()

var o = new Gpio.Pin("sim", 5)
var i = new Gpio.Pin("sim", 6)
i.Input()
o.Output(true)
while (!i.Read()) { Sleep(1) }      // about 7 ms later: RC * ln 2
```

This is the class `Simulation` of the package `devices`: `Simulation.Start(s)` makes any object of a class derived from it (with `Advance()`) the simulation that runs
alongside the program; the simulated GPIO chip, I2C bus and SPI device call `Simulation.Touch()` before every access.

**The pins of a program in another process.** `Circuits.PinLink` is the time of a program that runs somewhere else, with what it does to its pins; `new Circuits.LinkedPin(link, line, supply = 3.3V, pull = 45kOhm, fixedUp, fixedDown)`
puts a line of it into the circuit (`P`). The circuit runs 20 ms behind the program and gives every change its time step; when the program stands in the debugger the circuit stands too, at the same moment. PWM comes as frequency and
duty, and the circuit makes the edges - a period of fewer than 20 steps is fed as its average. `Feed(data, count, known)` takes the records (`native/abi/fire_pkg_abi.h`), `RunOn` lets the circuit run on while the program stands, `Nudge(seconds)` moves it a
little, `ProgramTime` is how far it has come, and `Circuit.RunLinked(until)` simulates without the clock (tests). spark's [simulation](../tools/spark.md#the-simulation) is made of this.

The way back: `link.Fetch(buffer)` gives what the circuit did with the pins, as records for the program. A `LinkedPin` hears the circuit with a hysteresis (high above 55 % of the supply, low below 45 %): `Sensed` is 1, 0 or undefined, `IsOpen` is true while nothing outside of the
chip holds the pin (more than 10 MOhm; a capacitor counts as holding), `IsOverpowered` while the circuit is stronger than the output. `new Circuits.LinkedAdc(link, address, channel, reference = 3.3V, bits = 8)` measures a voltage for a converter on the program's simulated I2C bus.

**The buses of the program.** `new Circuits.LinkedChip(link)` is a chip with a port for every channel or bit that was added: `AddInput(address, channel, reference = 3.3V, bits = 8)` measures for a converter on the program's simulated I2C bus,
`AddOutput(address, channel, reference = 3.3V, bits = 8, outputResistance = 10 Ohm)` gives the voltage of a number the program wrote, `AddSent(bit, supply = 3.3V)` is an output of a shift register at the simulated SPI device and `AddAnswer(bit, supply = 3.3V)` an input of one:
bits 0 to 7 are the last byte sent or the first byte of the answer, the next ones are registers behind it, up to 31. `VoltsAt`, `NumberAt`, `LevelAt`, `IsOpenAt` and `IsOverpoweredAt` tell what is at a port.

Set `Program` of a circuit to a `PinLink` before a drawing is loaded, and its `GpioLine`, `I2cAdc`, `I2cDac`, `SpiShiftOut`, `SpiShiftIn`, the `TextDisplay` and `GraphicDisplay` with `pins` = i2c and the `LedMatrix` with `pins` = spi belong to that program instead of this one.

A display has no registers whose last value would do. `Circuits.WrittenLog` keeps the records of what was written to one (`Take`), for a circuit that joins a running program (`Put`).

`Circuits.Renames` compares the names in a schematic with those it had before (`Find`), for who names its inputs and parts from outside.

## Speed

The first step after a change compiles the circuit:

1. **Plan.** Every node and branch gets its number; the parts of the package give their tables to the kernel (resistors and switches their conductance, capacitors
   and inductors their companion conductance and state, sources their curve) instead of being called every step.
2. **Sparse factorization.** The kernel decides the order of the pivots once and writes the elimination as a list of operations on the entries that are not zero
   (including the ones that fill in). A step only walks that list: a chain of 200 resistors and capacitors (202 unknowns) has 802 entries instead of 40804.
3. **Many steps in one call.** Without parts or instruments in fire, `Run(5ms)` is one call of the kernel; the scopes record into buffers of the kernel.
3. **Rest.** When some steps in a row change nothing - no voltage, no charge, no temperature - and no source, chip or part in fire goes with the time, the next steps are not computed: the time goes on and the scopes get their samples.
   Whatever changes the circuit - a switch, a knob, a pin - ends the rest at once.

A chain of 20 RC stages (41 unknowns), 5000 steps: 11 ms in the virtual machine (6.2 s before the kernel), 1.8 ms in a native build (166 ms before).

## Accuracy

The trapezoidal rule follows oscillations well; its error shrinks with the square of the time step. A source that jumps at time 0 starts from a resting circuit, so the
first step of an RC circuit is a little behind the exact curve (`5 * (1 - e^-1)` is 3.161, the simulation gives 3.151 with 100 steps). A node without a path to ground
(it hangs in the air, or only current sources and open switches reach it) gets a tiny conductance to ground (1e-12 S), so that it does not stop the simulation. A loop of voltage sources cannot be solved
(`ArgumentException`).

A switch that opens while a current flows through a capacitor makes the trapezoidal rule take half a step of that current along (the voltage moves by
`dt / 2C * i` once) - the same as in other simulators that use it.

What is much faster than the time step, the trapezoidal rule does not damp: a capacitor shorted by a switch (or an inductor left open) would keep
a current (a voltage) that changes its sign every step and never dies away. A capacitor current (an inductor voltage) that has changed its sign two steps in
a row is therefore replaced by the mean of the last two - the ringing is gone within three steps, and a signal the time step resolves is not touched.

## Schematics (`.biscuit`)

A circuit can also be **drawn**: a schematic is a list of elements on a grid, each between two points (the way Falstad's simulator places them). Pins at the same
point are connected, a wire connects its two ends, labels of the same text are one node. The schematic makes the parts of its circuit and connects their ports; every
change is applied at once.

```fire
#import "circuits"

var c = new Circuits.Circuit("rc")
var s = c.Schematic
s.Add("Source", 0, 8, 0, 0, "voltage=5V")               // from (0,8) [-] to (0,0) [+]
s.Add("Resistor", 0, 0, 8, 0, "resistance=1k", "r1")    // properties, then a name
s.Add("Capacitor", 8, 0, 8, 8, "capacitance=1uF", "c1")
s.Add("Wire", 0, 8, 8, 8)
s.Add("Ground", 0, 8, 0, 12)
c.Run(1ms)
print(s.Find("c1").PinVoltage(0))      // 3.15: the voltage at its first pin
print(s.ToText())                      // the schematic as the text of a .biscuit file
```

- **Elements:** `Circuits.Symbols.Catalog()` lists them with their properties (`category|type|name:kind=default;...`):
  Wire, Ground, Resistor, Capacitor, Inductor, Switch (`closed`, `momentary`, `normallyClosed`: `closed` then opens the contact, `bounce`), PushButton (in the palette only: a Switch with `momentary`), Source and Rail (`waveform` dc/sine/square, `voltage`, `frequency`, `offset`, `phase`, `duty`, `limit`: the most current, 0 none;
  `output`: false switches it off; a rail is a source to ground with one pin), CurrentSource, AudioInput (`device`: records from a sound device), AudioOutput (`device`, `fullScale`, `resistance`, `muted`: a loudspeaker), Speaker (in the palette only: an AudioOutput of 8 Ohm), Buzzer (`active`, `voltage`, `frequency`, `device`, `muted`), LogicInput, Diode, Zener, Led, Transistor and Mosfet (`model`, `flip`), Formula, OpAmp, Comparator,
  And/Nand/Or/Nor/Xor/Xnor (`inputs`), Not, Buffer, DFlipFlop, SRLatch, JKFlipFlop (`falling`, `reset`, `spacing`), SchmittTrigger (`lower`, `upper`,
  `inverting`), Counter, Timer555 (DFlipFlop, Counter and Timer555 also in Falstad's chip layout: `layout` = falstad puts their pins on all four sides as there,
  `spacing` 4 or 2; the 555 then takes its supply at the Vcc pin, `groundPin`), Potentiometer (`position`, `taper` linear/log/antilog; potentiometers with the same `group` turn together, like a stereo potentiometer), Transformer (`ratio`, `coupling`, `width`, `reverse`), Relay (`coil` both/start/end),
  Switch2 (`position`, `throws`, `centerOff`, `link`: switches of the same link move together), AnalogSwitch, AnalogSwitch2 (`swap`), Lamp, Fuse, Crystal,
  LightResistor, Thermistor, Memristor, SparkGap, TransmissionLine (`width`), Sweep (one pin, like a rail), RelayCoil and RelayContact (`label`), Jfet (`pChannel`, `flip`),
  Darlington, Thyristor and Triac (`smallGrid`, `legacy`: where Falstad puts the gate), Diac, Varactor, TunnelDiode, Unijunction (`flip`), the tubes VacuumDiode, Triode and Pentode (`model`, `parameters`, `flip`), VCVS, VCCS, CCCS, CCVS,
  CurrentConveyor, Ota, Optocoupler, the logic chips TFlipFlop, Latch, RingCounter, Multiplexer, Demultiplexer, HalfAdder, FullAdder, SipoShift, PisoShift,
  Adc, Dac, SevenSegmentDecoder, SevenSegment (`mode`: logic, cathode or anode - made of LEDs with one more pin, `color`, `rated`; `layout` = falstad puts that pin where Falstad's display has it), Monostable, PhaseComparator, Vco (always in Falstad's chip layout; `bits`, `spacing` and the options of the
  chip) and TriState (`flip`: the control on the other side); sources and rails also have the waveforms triangle,
  sawtooth and noise, LogicOutput, Probe (`measure` voltage - the value now -, max, min, peakToPeak, average, rms or frequency, from what it recorded), Multimeter (`mode` dc/ac/ohm/amps),
  Oscilloscope (pins CH1, CH2 and GND - without a wire at GND it measures against ground -; `timePerDiv`, `trigger`, `triggerLevel`, `triggerSource` 1/2, `range`, `range2`, `display` time/spectrum/xy, `maxFrequency`, `fftSize`, `persistence`),
  Scope (`probe` = the name of an element or one of its pins - `R1.2` counted from 1, or the name of a port of its part: `Q1.B` -, `quantity`
  voltage/current/power (v * i), `timePerDiv` (the time base: 10 divisions across; 0 = one step per pixel), `trigger` free/rising/falling through `triggerLevel`,
  `display` time, xy (the current of the element over its voltage, its characteristic curve) or spectrum - an FFT analyzer: the last `fftSize` samples (128 .. 4096, default 512) taken at twice `maxFrequency` (default 20kHz; 0: at the rate of the simulation, the axis automatically), Hann window, in dB below the strongest line of the last moments, computed natively; `range`; `persistence`, the afterglow of the screen: the time in which a light falls to 1/8, like `300ms` - 0, the default: none -, with it a spectrum also shows what happened between two pictures), Label (`text`), Pin (`port`: a port of the circuit, so a schematic can be a subcircuit), Text, and the parts at the simulated devices: GpioLine,
  I2cAdc, I2cDac, SpiShiftOut, SpiShiftIn (see [Parts at the simulated devices](#parts-at-the-simulated-devices)), Keypad (`layout` 4x4/4x3, `bounce`, `pressed`), TextDisplay (`size` 16x2/20x4/16x4/20x2/8x2,
  `pins` 4bit/8bit/i2c, `address`, `color` green/blue), Motor (`voltage`, `speed`, `stallCurrent`, `idleCurrent`, `startTime`, `inductance`, `load`, `held`, `fan`: how it looks), Servo (`minPulse`, `maxPulse`, `range`, `turnTime`),
  GraphicDisplay (`size` 128x64/128x32, `pins` i2c/4wire, `address`, `color` white/blue/two: yellow above blue), LedMatrix (`modules`, `pins` 3wire/spi, `color`), Stepper (`wires` 4wires/5wires/board, `steps`, `voltage`, `resistance`, `inductance`, `rate`),
  RotaryEncoder (`module`, `detents`, `edge`, `bounce`, `position`, `pressed`), DipSwitch (`count`, `bounce`, `closed`), RgbLed (`common` cathode/anode, `rated`), LedBar (`count`, `color`, `rated`).
- **Pins:** two-pin elements at their two points (a source and a diode: `-`/anode at the first point); a transistor has its base at the first point and collector and
  emitter 2 units to the sides of the second, an op amp its inputs 2 units to the sides of the first point and the output at the second, a gate its inputs 2 units apart
  - all as in Falstad's simulator (a unit of the grid is 8 of its pixels). Chips (555, flip-flops, counter, the logic chips) are boxes with their pins down the left and right side
  (`spacing` units apart). A potentiometer has its ends on the axis and the wiper at the middle, as far to the side as the second point says; a transformer has
  its primary along the left and the secondary along the right side, `width` units long; a relay has the common contact at the first point, the two
  contacts 2 units to the sides of the second and the coil below them.
- **Values** are numbers with an SI prefix and a unit after it (`4.7k`, `10uF`, `2.2µH`, `1meg`) or expressions of the parameters of the circuit (`2*R + 1k`): they are
  worked out again when a parameter changes.
- `s.Operate(e, value)` moves a part as a hand does while the circuit runs - a switch, a logic input (`"true"`), a selector switch or a potentiometer (its position; the
  `group` or `link` moves along), the temperature or the light at a sensor, the dial of a multimeter (`"ohm"`), a source (`"voltage=3.3;output=true"`), a blown fuse (`""` puts in a new one), whether a sound is muted - and says whether that changed anything; `Circuits.Schematic.CanOperate(e)`, `Circuits.Schematic.State(e)`: how it stands now, as `Operate` takes it. The part stays the same object, it is not made again as by `Set`.
- `s.Move(e, x1, y1, x2, y2)`, `s.Set(e, key, value)`, `s.Rename(e, name)`, `s.Remove(e)`, `s.Clear()`, `s.Find(name)`, `s.PartOf(name)`; an element tells `PinCount`,
  `PinX(i)`/`PinY(i)`, `PinVoltage(i)`, its `Part` and an `Error` when its part could not be made (an unknown model).

`schematic.Netlist()` gives the circuit in words: each part with its values and the node every pin is on, the nodes with the pins that meet there, and what is wrong (a pin connected
to nothing, no ground). `Netlist(true)` adds the voltage of each node, once the circuit has run. Values that are as usual are left out.

#### Changing a circuit by names

`schematic.Change(changes)` changes the circuit without points of the grid: a program says which pin goes to which node, where the parts stand and how the wires run is found
(near what they go to, with few bends, around other parts). One change a line (or with `;` between):

| | |
| --- | --- |
| `add Resistor R2 resistance=1k a->VCC b->N1` | a part: its kind, its name (without one the next free), its values, its pins with the node each goes to. A value alone is the main one (`add Resistor R2 1k`) |
| `add Led D2 color=blue resistance=470 a->N4 b->GND` | an LED and a resistor in series with it, as two parts |
| `remove C1` | takes it out, with the wires that would lead nowhere then |
| `connect R1.b C1.a` | joins the two nodes |
| `connect C1 a->N2` | the pin leaves the node it was on and goes to this one |
| `disconnect R1.b` | the pin leaves its node; what else is on it stays together (the part moves when it has to) |
| `set R1 resistance=470` | a value |

A node is `GND`, a name as `Netlist` gave it before the changes (`N1`, `VCC`), a pin (`R1.a`) or a new one (`N99`). Parts without a name are `#1`, `#2`, ... as in `Netlist`. The result is `""`, or why it
cannot be done: then nothing of it was. `Change(changes, true)` only tells that. In a `CircuitView` its own `Change` is one step of the undo.

```fire
#import "circuits"
var circuit = new Circuits.Circuit()
var schematic = new Circuits.Schematic(circuit)
print(schematic.Change("add Rail VCC voltage=5\nadd Resistor R1 330 a->VCC b->N1\nadd Led D1 a->N1 b->GND"))
print(schematic.Netlist())
```

### The file and the generated class

A `.biscuit` file is that text: JSON with the elements (`type`, `name`, `from`, `to` and the properties that differ from the defaults), optionally `class`, `namespace`,
`timeStep` and `parameters`. Like a `.fxml` file ([UI markup (.fxml)](../ui/markup.md)) it is compiled into a script: **one class**, named like the file (or `class`), that derives from
`Circuits.Circuit`, loads the schematic in its constructor and has a field for every named element, typed with its part.

```fire fragment
#include "Amp.biscuit"          // in a project the file is compiled with the others, no #include

var amp = new Amp()
amp.Run(1ms)
print(amp.out.PinVoltage(0))    // the LogicOutput "out"
amp.rf.Resistance = 22kOhm      // the Resistor "rf"
amp.Parameter("gain", 4)        // a value "gain*1k" follows
```

The fields are set again whenever the schematic makes its parts anew (`OnBuilt()`, which a derived class can override too). `forge biscuit Amp.biscuit` shows the script.

### Inputs and outputs

`"ports"` lists the **inputs and outputs** of the circuit: each a port of the circuit, seen from outside, bound to a pin of an element - `R1.2` is the second
pin of R1 (counted from 1), `Q1.B` the port named B of its part:

```json
"ports": [
  {"name": "In", "direction": "input", "pin": "R1.1", "color": "#E03030"},
  {"name": "Out", "direction": "output", "pin": "C1.2", "color": "#9040E0"}
]
```

The schematic puts a port of that name on the node of the pin (`AddPort`, as a Pin element does), so the generated class can be a part of another circuit:
it gets a member `Circuits.Port In` per port, marked `[Colorize 0xE03030]` - the editor shows `amp.In` in the color of the port (SPEC 5.12).

```fire fragment
var amp = new Amp()
var top = new Circuits.Circuit("top")
top.Add(amp)
var v = new Circuits.VoltageSource(1V)
top.Add(v)
v.A.Connect(amp.In)
v.B.Connect(top.Ground)
top.Run(1ms)
print(amp.Out.Voltage)
```

A port that names no element or pin, a name used twice or by an element is reported (`PortDefinition.Error`; the generator refuses a name of an element
or of a member of `Circuits.Circuit`). Renaming an element moves the bindings along. In fire: `s.PortDefinitions()` (`Name`, `Direction`, `Pin`, `Color`,
`Error`), `s.AddPortDefinition(name, direction, pin, color)` (an empty name or color: the next free one, `In1`/`Out1`, red, violet, orange, blue, green, ...),
`s.SetPortDefinition(index, key, value)`, `s.RemovePortDefinition(index)`, `s.PinNames()`.

## The circuit view (`#import "circuits.ui"`)

`UI.CircuitView` is a control of the [UI library](../ui/README.md) that shows a circuit as a live schematic, like Falstad's simulator: wires and leads coloured by their voltage
(green positive, red negative, grey 0 V; `voltageRange`), dots running with the current through the parts and the wires, LEDs that light up, logic outputs, probes,
scopes drawn into the schematic. While `running` it simulates in real time at the speed of the circuit (`Circuit.Speed`, see "Real time"; Space pauses).

![The 555 blinker that comes with spark, running in a CircuitView](../images/circuit-view.png)

```fire fragment
#import "circuits.ui"
#include "Blinker.biscuit"

var fb = new Framebuffer(800, 460)
var win = new Window(fb, "Circuit")
var ui = new UI.Root(fb, win)
var blinker = new Blinker()
var view = new UI.CircuitView(blinker, 0, 0, 800, 460)
ui.Add(view)
ui.Tick()                   // the first layout: now the view knows its size
view.FitToView()
ui.Run()
```

A click toggles switches (a `momentary` one while it is held) and logic inputs - also when the view is `readOnly`. Without `readOnly` the schematic is edited right in the view:

| | |
|---|---|
| place | `view.BeginPlace("Resistor")` (from a palette, a menu, a toolstrip of the program); then a click places it with its default length, a drag gives length and direction; Esc stops |
| wires | drag from a pin (or `BeginPlace("Wire")`, W); wires go along the grid |
| select | click, a rectangle on empty space, Ctrl+A; `Selection()`, `SelectedElement`, `OnSelect` |
| move, stretch | drag the selection; drag an end of a selected element |
| rotate, flip, duplicate, delete | R (Shift+R counterclockwise), F, Ctrl+D, Del (or `RotateSelection(ccw)`, `MirrorSelection(horizontal)`, ...) |
| copy, paste | `SelectionText()` gives the selection as JSON (the format of the file), `PasteText(text)` inserts it a little offset and selects it; names stay when they are free |
| find, replace | `FindNext(text, backwards)` selects and shows the next element whose name or value contains the text; `ReplaceAll(find, replacement, selectionOnly)` |
| undo, redo | Ctrl+Z, Ctrl+Y / Ctrl+Shift+Z (`Undo()`, `Redo()`) |
| properties | double click or Enter: the view's own editor, or `OnEdit` of the program |
| the circuit | `SetCircuitProperty("class" / "namespace" / "timeStep", text)` and `CircuitProperty(key)` (with undo); `Positions()` lists what can be operated while it runs (potentiometers - a group once -, switches, push buttons, selector switches, logic inputs) and `Operate(index, value)` operates it; `Ports()` lists the Pin elements and the parts bound to devices; `PortLines()` the inputs and outputs (`index|name|direction|pin|color|error`), `AddPort(direction, pin)`, `SetPort(index, key, value)`, `RemovePort(index)` change them with undo |
| zoom, pan | the wheel zooms at the pointer, the middle or right button pans; `FitToView()` |
| context menu | a right click without dragging: on an element Attach Scope (voltage, current, power), an XY scope, Attach FFT Analyzer; on a pin a scope for that pin; properties, rotate, flip, duplicate, delete; on a scope time, spectrum or XY; on empty space run, reset, select all, fit, grid, values, current. `AttachScope(e, quantity, display)` does the same from a program |

The view draws at the full resolution of the screen (a UI.Root with `Scaling` above 1): lines and text are sharp, not stretched. Changes that keep the connections
(moving a scope, a text, or a group as a whole) do not compile the circuit again - the simulation and the scopes go on.

**Info box.** While exactly one element is selected, a box at the top right shows its values, like the one at the bottom right of Falstad's simulator: its kind
and name, its properties with a unit, the voltage across it, the current through it and the power (a part with more pins: the voltage of each pin). For a scope
(also as FFT analyzer or XY) and a probe it shows what was recorded: max, min, peak to peak, average, rms, frequency and period, the time it covers - and for a
spectrum the strongest line and the width of a bin. `InfoLines(e)` gives the lines. The box grows with its values and does not shrink again, so it stands still while they
change quickly; another element starts with its own width.

**Colours.** The view takes the ground of the theme of its root, and in a light theme (`Root.Dark` false) lines, texts, wires and marks are dark; it follows when
the theme changes. The screens of the scopes, the light of LEDs, displays and lamps and the colours of the inputs and outputs are the same in both. With
`ThemeColors = false` the view has a dark ground of its own in every theme.

`OnChange` (or `TakeChanged()`) reports every change - `view.Schematic.ToText()` is the file to save.

## Parts as they look (`UI.CircuitFace`)

`UI.CircuitFace` shows **one** part of a schematic as the real thing looks - a switch with its lever, a push button, a knob with a scale, an LED that is as bright as its current
makes it, a lamp, digits, an oscilloscope - and lets you operate it while the circuit runs. It is an element of the markup, so a front panel is a `.fxml` file:

![A front panel of circuit faces, dark](../images/circuit-faces-dark.png)

![The instruments: multimeters, sensors, relays, a power supply, generators, fuses, a speaker, a buzzer, a microphone and a display made of LEDs](../images/circuit-instruments-dark.png)

![Three power supplies: 5 V without a limit, one at its limit of 20 mA with an LED, one below its limit with the knob on A, one of 5 V with a battery of 12 V at it and neither light lit](../images/circuit-supplies-light.png)

![The oscilloscope with two channels: over the time, as a spectrum, XY, and small without knobs](../images/circuit-scopes-light.png)

```xml
<Window Class="Panel" Title="Front panel" Width="700" Height="470" namespace:circuits="UI">
  <StackPanel Orientation="Horizontal" Spacing="22">
    <circuits:CircuitFace Show="Main" Caption="Main switch"/>
    <circuits:CircuitFace Show="Count" Key="C" Tone="blue"/>
    <circuits:CircuitFace Show="Scope" Width="440" Height="270"/>
  </StackPanel>
</Window>
```

`Show` is the name of the element in the drawing; the circuit is `Circuit`, or without it the data context (`window.SetDataContext(new Board())`, `DataContext="{Binding Board}"` at
the panel around the faces). The element is looked up again when the schematic changes; without one there is an empty frame, and the tooltip says why. The sample **FrontPanel**
(Help > Samples > Circuits) is the panel of the picture ([light](../images/circuit-faces-light.png)). In code: `ui.Add(new UI.CircuitFace(circuit, "S1", x, y))`. With `Steady` a face shows a circuit that stands: an LED is as bright as its current of this moment, and one that is dimmed with PWM keeps its average.

| Element | Looks like | Mouse, touch | Keys (with the focus) |
|---|---|---|---|
| Switch | toggle switch | a click or the wheel | Space, up, down |
| Switch with `momentary` | push button | held as long as it is pressed; Shift+click keeps it down until the next one | Space, Enter: as long as the key is down |
| Switch2 | selector switch | a click beside the knob takes that position, one on it the next | arrows, Home, End, Space |
| LogicInput | slide switch | a click | Space, 0, 1, arrows |
| Potentiometer | knob with a scale | drag around it, or from its middle up and down; Shift: ten times finer; the wheel; a double click asks for a value (`4.7k`, `30 %`) | arrows, Page Up/Down, Home, End; Enter asks |
| Led, Lamp, LogicOutput | light | | |
| SevenSegment | digits in one housing; `Show="A1,A2,A3"`: several, from left to right | | |
| Probe | display with its value, five times a second | | |
| Scope | oscilloscope, one channel | knobs for volts (a click: as it fits), time and trigger (a click: free, rising, falling); wheel on the screen: time; drag it: up and down, when stopped also back in time; YT/FFT: over the time or a spectrum; RUN/STOP | Space, left/right: time, up/down: volts, Page Up/Down: level, T: trigger, M: the display, + and - |
| Oscilloscope | the same with two channels; also XY | a click on a number at the top chooses the channel of the knobs; the trigger goes through both | also 1 and 2: the channel |
| Multimeter | hand-held meter; `OL` beyond its range, `Err` for ohms at a voltage | a click on V=, V~, Ω, A=, or the wheel | left, right |
| Thermistor, LightResistor | thermometer, sensor with a slider | drag, the wheel; a double click asks for a value | arrows, Page Up/Down, Home, End; Enter asks |
| Source, Rail with dc | power supply that shows its volts and amperes | the knob (Shift: finer) for the voltage or, with the switch V/A, the limit of the current - its right end is no limit; the button *Output*; a double click asks (`5 V`, `20 mA`). *CV* is lit while the voltage holds, *CC* while the limit does, neither while a higher voltage outside leaves a supply with a limit without a current (the display shows that voltage and 0 A, the tooltip says why) | arrows, Page Up/Down; V, A: what the knob turns; Space: output; Enter asks |
| Source, Rail with another waveform, Sweep | function generator | knobs for Hz and V, buttons for the waveform and the output; a double click asks (`2.5k`, `3 V`) | left/right: Hz, up/down: V, F: waveform, Space: output |
| Relay, RelayCoil | relay with its armature | | |
| Fuse | glass fuse, whole or blown | a click on a blown one replaces it | Space |
| AudioOutput, Buzzer, AudioInput | speaker, buzzer, microphone, with ten lights for how loud it is | a click mutes it | Space |
| Keypad | keypad with its keys; the ones that are pressed have a ring | a key is held as long as it is pressed; Shift+click keeps it down until the next click, so that several are | the digits, A to D, * and #: as long as the key is down |
| TextDisplay | text display with its dots, green or blue; dark without its light, empty without a supply | | |
| Motor | motor with a disc on its shaft, or a fan (`fan`), its rpm and ten marks for the load; faster than the eye follows it is a blur | pressed it is held; the wheel is the load, in steps of 5 % | Space: held as long as the key is down; arrows: the load; Home: none |
| Servo | servo with its horn on a scale, the angle and the length of the pulses | | |
| GraphicDisplay | module with its dots, white, blue or yellow above blue; as bright as its contrast | | |
| LedMatrix | 8 x 8 LEDs for each module, as bright as they are driven | | |
| Stepper | motor with a hand on its shaft, the angle and the steps it has gone | | |
| RotaryEncoder | knob with a mark and its rests; pressed it has a ring | the wheel or a drag around it turns it rest by rest, its middle is the button | arrows; Space: the button |
| DipSwitch | housing with its switches | a click on a switch | the digits: that switch |
| RgbLed | clear LED that shines in the mixed colour | | |
| LedBar | bar with its LEDs | | |

![A keypad, text displays, motors, fans and servos](../images/circuit-devices-light.png)

![Graphic displays, LED matrices, stepper motors, rotary encoders, a DIP switch, a bar of LEDs and LEDs with three colours](../images/circuit-screens-light.png)

- `Caption` and `Link` are the two lines below it (`HideCaption` leaves them out), `Tone` the colour of a cap, a light or digits, `Zoom` its size - the size follows from the kind;
  only an oscilloscope takes `Width` and `Height` (320 x 200 and more, below 420 without knobs). It draws itself, sharp at every scaling, and follows dark and light.
- What a hand does at an instrument is not written into the drawing of a `.biscuit`: the properties of the element in memory change, the file does not.
- `Key="C"`: a key of its own (a letter or a digit) that works while any face of the same container has the focus. On a touch screen each finger holds its own button.
- `OnOperate` is called when the user moved it. The tooltip tells the state in words: `on, 9.1 mA`. An LED above twice its rated current gets a warning sign.
- The faces keep the circuit running in real time while they are shown, together: many faces and a `CircuitView` of the same circuit do not make it run faster. `Running = false`: the
  program runs the circuit. They read it at most 30 times a second and draw only what changed.

## The circuit editor of spark

![The circuit editor of spark](../images/spark-circuit.png)

spark opens `.biscuit` files in its circuit editor (Add > New > Circuit makes one). In the middle is the CircuitView itself, running live in a fire program of its own,
so the editor draws and simulates exactly like a program does; around it are the palette of parts (from `Circuits.Symbols.Catalog()`, each with a small picture of its
symbol) and the tools. The palette is the tool window **Toolbox**, docked at the left edge: it appears while a circuit is the active document and hides
again when another document is active (unless it is pinned); closed while a circuit is active, it stays closed until **View > Toolbox** (there while a circuit is active) brings it back. The tool strip **Edit** works for every document - undo, redo, cut, copy, paste, delete, select
all, find and replace (Ctrl+F / Ctrl+H, F3 and Shift+F3 search on), go to definition and toggle comment (these two only in scripts); in a circuit, copy puts the
selected elements on the clipboard as JSON and paste inserts them, so they also go from one circuit to another. The tool strip **Simulation** is on while a
circuit is active: pause/run, reset, the steps per frame (1 to 10k, behind the tempo symbol, or **Real time**, see [Real time](#real-time)), rotate clockwise and counterclockwise, flip horizontally and
vertically, fit to view, **Import** (a Falstad file or the clipboard), **Samples** and **Properties**. The embedded view takes the accent color of spark. The properties of the selected element (name, values with
units, models of the library, choices) are edited in the tool window **Properties** of spark (View > Properties; by default under the Solution Explorer), the same
window the UI markup editor uses - a table like the property grid of .NET: names and values with lines between the cells, categories that fold, sorted by
category or by name, a column border to drag and a description of the selected row; double click or Enter on an element puts the focus into its first field.
With nothing selected the window shows the **circuit** itself: the class and namespace of the generated class, the **time step** of the simulation, and under
**Positions** a control for everything that is operated while the circuit runs - a slider for each potentiometer (one for a `group`; dragged, it sets the
position when it is let go, keys and the wheel at once), an on/off box for
switches and logic inputs, a button for push buttons (closed while it is held), a list for selector switches. **Properties** in the tool strip Simulation opens the same
settings as a dialog, with the **inputs and outputs** of the circuit: a row per port with its color (a palette or any `#RRGGBB`), its name, input or output, the
pin it is bound to (a list of the pins of the schematic, or typed: `R1.2`, `Q1.B`) and what is wrong with it; **Add input** / **Add output** make a new one
with the next free name and color; the dialog follows every change at once (its rows are bound to a model that the schematic's reports update). Right-clicking
any pin (also of a wire or a ground) offers **Make Pin an Input/Output of the Circuit** - an element without a name gets one first (R1, W2, ...) - or removes the
port bound there. The drawing marks every bound pin with a dot in the color of its port and its name (`> In1` for an input, `Out1 >` for an output).

**Samples** loads one of the example circuits of the editor (files of the extension, `tools/spark/ext/circuit/samples`): an RC
low-pass, an LC tank, a bridge rectifier, a Zener regulator, a transistor switch, an inverting amplifier, a Schmitt trigger oscillator, a 555 blinker, a
counter with a 7-segment display and a full adder. When a circuit is already drawn, the editor asks before it replaces it (Undo brings it back) - the same
for the import.

**Import** takes a circuit of Paul Falstad's simulator - the XML file it saves now (`<cir ...>` with a tag per element), or the older text of File > Export As
Text, from a file or the clipboard - and keeps its drawing: the points are
divided by 8, wires, resistors, capacitors, inductors, sources and rails (DC, sine, square; triangle and the like as square), current sources, switches, diodes, Zeners,
LEDs, transistors, MOSFETs, op amps, comparators, gates, potentiometers, transformers, JK flip-flops, Schmitt triggers, relays (the first pole), two-way and
analog switches, lamps, fuses, memristors, spark gaps, LDRs, thermistors, transmission lines, sweeps, noise, triangle and sawtooth sources, rails with a slider,
relay coils and contacts, JFETs, Darlingtons, thyristors, triacs, diacs, unijunction transistors, varactors, tunnel diodes, triodes, current conveyors, OTAs, optocouplers, the controlled
sources whose expression is linear, D flip-flops, 555 timers and counters (in Falstad's chip layout, `layout` = falstad), T flip-flops, latches, ring counters, multiplexers,
demultiplexers, adders, shift registers, ADCs, DACs, 7-segment decoders and displays, monostables, VCOs, phase comparators, tri-state buffers, logic inputs and outputs, probes,
labels, texts and scopes become elements. What the package has not got (latches with enable pins, 14- and 16-segment displays, displays with a colon, nonlinear controlled sources, saturation of a transformer, ...) is
listed. Of the 373 example circuits in text form, 336 come over without leaving an element out. In the XML format the values come from the named attributes; pots
linked there (`li`) get a common `group`, the scopes look at the first value of their plot.
`forge falstad circuit.txt -o circuit.biscuit` (or `circuit.xml`) does the same on the command line.

**In the spark written in fire** the editor is the extension `spark.circuit` (`tools/spark/ext/circuit`): the CircuitView runs **in spark's own
process** (circuits.ui is fire; the kernel of the simulation runs in its thread) and pauses while another document is shown. The palette of
`Circuits.Symbols.Catalog()` - each part with the picture of its symbol - with a filter (a row starts placing
that part) is the panel **Toolbox** of spark (docked at the left, View > Toolbox shows it again); it places the parts in the circuit editor that
is active. In the strip of the document run/pause, reset, the speed, rotate both ways, mirror both ways, fit, *Ports...* (the panel of the inputs
and outputs: a row each with its colour - a click on it offers the palette of colours and a field for `#RRGGBB` -, its name, input or output, its pin
and remove; *Add input*, *Add output*), *Samples...* (ten examples; Undo brings the circuit back), *Import* (a Falstad file named
in the bar, or the clipboard, through `forge falstad`) and *Script* (the problems and the class forge makes of the file, from `generate` of forge serve). The selected element - name, the
properties of its kind with their unit and default, its values now - or, with nothing selected, the circuit - class, namespace, time step, speed,
the positions to operate - a potentiometer as a slider, a push button as a button that is closed while it is held, switches and logic inputs on or
off, a selector switch as a choice - and the pins of the inputs and outputs - are rows of spark's Properties panel (`Spark.PropertySet`). Undo, copy
and paste (the JSON of the file), find and replace go through the view. An example or an import asks before it replaces a drawn circuit
(an empty one is replaced at once); Undo brings the old one back.

**Help > Samples > Circuits** has four projects that use a drawn circuit in a program: *FrontPanel* (the parts of `Board.biscuit` [as they look](#parts-as-they-look-uicircuitface), in
markup), *RcFilter* (the class of `RcFilter.biscuit` in a circuit of the
program, driven at its input `In`, read at `Out`, a part changed while it runs) and *AudioFuzz* (tones through a diode clipper with a tone filter,
`Fuzz.biscuit`: `ProcessAudio` with its `AudioInput` and the port `Out`, played clean and distorted on the sound device). The fourth, *TrafficLight*, goes the other way: the pins of a program drive the circuit, shown in the
[simulation](../tools/spark.md) of spark while you debug it (F5).

## The simulation of spark

A `.fsim` file is a page with the visible parts of circuits, the parts of the section [Parts as they look](#parts-as-they-look-uicircuitface), which spark shows
and operates while the circuits run ([spark](../tools/spark.md#the-simulation)). It is JSON with one entry per line:

```json
{
  "format": 1,
  "circuits": [
    { "name": "Board", "file": "../Board.biscuit" }
  ],
  "objects": [
    { "show": "Board.Main", "at": [ 24, 24 ], "caption": "Main switch" },
    { "show": "Board.Scope", "at": [ 200, 352 ], "size": [ 480, 288 ] }
  ]
}
```

`file` is relative to the `.fsim`; `show` is the name of the circuit and of the element. An object can also have a `key` (operates it from the keyboard) and a
`color`. Fields that spark does not know stay in the file.

## Coming next

More ICs (counters with load, custom logic), more parts at the simulated devices (I2C sensors with their own registers, an SPI ADC), and more of Falstad's elements for the import.
