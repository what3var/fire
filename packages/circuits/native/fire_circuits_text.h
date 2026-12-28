/* A text display with the controller HD44780 (Circuits.TextDisplay) and a servo (Circuits.Servo): two chips of fire_bridge_circuits.h (CirChip) whose state is in `st`.
 *
 * The display hears its bus as the real one does: with every falling edge of E it takes RS and the data as they were while E was high - eight bits, or after "function set" four, two
 * times. On the I2C bus an expander of eight bits (PCF8574, as on the usual boards) stands before it: every byte written is the state of its outputs - bit 0 RS, 1 RW, 2 E, 3 the
 * light, 4 to 7 the data. It is never busy, and nothing is read back. Without its supply it forgets everything.
 *
 * Included by fire_bridge_circuits.h, everything under the kernel lock. */

enum { CIR_T_POWER = 0, CIR_T_ADDRESS, CIR_T_GLYPHS, CIR_T_FORWARD, CIR_T_FOLLOW, CIR_T_ON, CIR_T_CURSOR, CIR_T_BLINK, CIR_T_SHIFT, CIR_T_WIDE, CIR_T_LINES, CIR_T_HALF,
       CIR_T_VERSION, CIR_T_E, CIR_T_RS, CIR_T_RW, CIR_T_DATA, CIR_T_LIGHT, CIR_T_BYTES, CIR_T_LOW,
       CIR_T_TEXT = 20, CIR_T_GLYPH = CIR_T_TEXT + 128, CIR_T_SIZE = CIR_T_GLYPH + 64 };   /* (TEXT: the 80 characters at their addresses; GLYPH: the eight of its own, a row of five dots each) */

static void cir_textBegin(CirChip* c) {
    int i;
    const double version = c->st.n == CIR_T_SIZE ? c->st.d[CIR_T_VERSION] : 0;
    /* as it is when it gets its power: eight bits, one line, off, full of blanks */
    cir_dAssign(&c->st, CIR_T_SIZE, 0.0);
    for (i = 0; i < 128; i++) c->st.d[CIR_T_TEXT + i] = 32;
    c->st.d[CIR_T_FORWARD] = 1; c->st.d[CIR_T_WIDE] = 1; c->st.d[CIR_T_LINES] = 1; c->st.d[CIR_T_HALF] = -1;
    c->st.d[CIR_T_LIGHT] = 1; c->st.d[CIR_T_POWER] = 1; c->st.d[CIR_T_VERSION] = version + 1;
}
/* The next place: with two lines 0 to 39 and 64 to 103, with one 0 to 79. */
static int cir_textStep(int at, int lines, int by) {
    if (lines == 1) return (at + by + 80) % 80;
    at = (at >= 64 ? at - 64 + 40 : at) + by;
    at = (at + 80) % 80;
    return at >= 40 ? at - 40 + 64 : at;
}
static void cir_textByte(CirChip* c, int rs, int b) {
    double* s = c->st.d;
    const int lines = (int)s[CIR_T_LINES];
    int i, at = (int)s[CIR_T_ADDRESS];
    s[CIR_T_VERSION] += 1;
    if (rs) {
        const int by = s[CIR_T_FORWARD] != 0 ? 1 : -1;
        if (s[CIR_T_GLYPHS] != 0) { s[CIR_T_GLYPH + (at & 63)] = b & 31; s[CIR_T_ADDRESS] = (at + by) & 63; return; }
        s[CIR_T_TEXT + (at & 127)] = b;
        s[CIR_T_ADDRESS] = cir_textStep(at, lines, by);
        if (s[CIR_T_FOLLOW] != 0) s[CIR_T_SHIFT] = ((int)s[CIR_T_SHIFT] + by + (lines == 1 ? 80 : 40)) % (lines == 1 ? 80 : 40);
        return;
    }
    if (b & 128) { at = b & 127; s[CIR_T_GLYPHS] = 0; s[CIR_T_ADDRESS] = lines == 1 ? at % 80 : (at & 64) | ((at & 63) % 40); }
    else if (b & 64) { s[CIR_T_GLYPHS] = 1; s[CIR_T_ADDRESS] = b & 63; }
    else if (b & 32) {
        /* (a change to four bits holds from the next edge on) */
        s[CIR_T_WIDE] = (b & 16) != 0; s[CIR_T_LINES] = b & 8 ? 2 : 1; s[CIR_T_HALF] = -1;
    } else if (b & 16) {
        const int by = b & 4 ? 1 : -1, all = lines == 1 ? 80 : 40;
        if (b & 8) s[CIR_T_SHIFT] = ((int)s[CIR_T_SHIFT] - by + all) % all;   /* (to the right: the window goes to the left) */
        else if (s[CIR_T_GLYPHS] == 0) s[CIR_T_ADDRESS] = cir_textStep(at, lines, by);
    } else if (b & 8) { s[CIR_T_ON] = (b & 4) != 0; s[CIR_T_CURSOR] = (b & 2) != 0; s[CIR_T_BLINK] = b & 1; }
    else if (b & 4) { s[CIR_T_FORWARD] = (b & 2) != 0; s[CIR_T_FOLLOW] = b & 1; }
    else if (b & 3) {
        if (b == 1) { for (i = 0; i < 128; i++) s[CIR_T_TEXT + i] = 32; s[CIR_T_FORWARD] = 1; }
        s[CIR_T_ADDRESS] = 0; s[CIR_T_GLYPHS] = 0; s[CIR_T_SHIFT] = 0;
    }
}
/* E has fallen: `data` has the lines D0 to D7 (with four lines at the pins D4 to D7 the others are 0). */
static void cir_textEdge(CirChip* c, int rs, int rw, int data) {
    double* s = c->st.d;
    if (rw) return;
    if (s[CIR_T_WIDE] != 0) { cir_textByte(c, rs, data); return; }
    if (s[CIR_T_HALF] < 0) { s[CIR_T_HALF] = data >> 4; return; }
    data = (int)s[CIR_T_HALF] << 4 | data >> 4;
    s[CIR_T_HALF] = -1;
    cir_textByte(c, rs, data);
}
/* The state of its lines, as they are now. */
static void cir_textLines(CirChip* c, int rs, int rw, int e, int data) {
    double* s = c->st.d;
    if (s[CIR_T_E] != 0 && !e) cir_textEdge(c, s[CIR_T_RS] != 0, s[CIR_T_RW] != 0, (int)s[CIR_T_DATA]);
    s[CIR_T_E] = e; s[CIR_T_RS] = rs; s[CIR_T_RW] = rw; s[CIR_T_DATA] = data;
}
/* A byte written to the expander at the I2C bus. */
static void cir_textPort(CirChip* c, int b) {
    /* (before the first step nobody knows whether it has a supply: the bytes count, cir_textExecute looks) */
    if (c->st.n != CIR_T_SIZE) cir_textBegin(c);
    if (c->st.d[CIR_T_POWER] == 0) return;
    if ((c->st.d[CIR_T_LIGHT] != 0) != ((b & 8) != 0)) { c->st.d[CIR_T_LIGHT] = (b & 8) != 0; c->st.d[CIR_T_VERSION] += 1; }
    c->st.d[CIR_T_BYTES] += 1;
    cir_textLines(c, b & 1, b >> 1 & 1, b >> 2 & 1, b & 0xF0);
}
/* The pins: plus, minus, then RS, RW, E and D4 to D7 or (flags 2) D0 to D7; flags 1: at the I2C bus, plus and minus alone. High is more than 2.2 V - 3.3 V logic is enough -, or
 * half of a lower supply. */
static void cir_textExecute(CirChip* c, const double* x, double dt) {
    const double minus = cir_chipVolts(c, x, 1), supply = cir_chipVolts(c, x, 0) - minus, high = minus + cir_min(2.2, supply / 2);
    const int wide = c->flags & 2;
    int i, data = 0;
    if (c->st.n != CIR_T_SIZE) cir_textBegin(c);
    if (supply < 2.5) {
        /* (a millisecond without its supply is nothing) */
        if (c->st.d[CIR_T_POWER] == 0) return;
        c->st.d[CIR_T_LOW] += dt;
        if (c->st.d[CIR_T_LOW] > 1e-3) { cir_textBegin(c); c->st.d[CIR_T_POWER] = 0; c->st.d[CIR_T_LIGHT] = 0; }
        return;
    }
    if (c->st.d[CIR_T_POWER] == 0) cir_textBegin(c);
    c->st.d[CIR_T_LOW] = 0;
    if (c->node.n < (size_t)(wide ? 13 : 9)) return;
    for (i = 0; i < (wide ? 8 : 4); i++) if (cir_chipVolts(c, x, (size_t)(5 + i)) > high) data |= 1 << (wide ? i : i + 4);
    cir_textLines(c, cir_chipVolts(c, x, 2) > high, cir_chipVolts(c, x, 3) > high, cir_chipVolts(c, x, 4) > high, data);
}

/* ---- a servo: signal, plus, minus. The length of a pulse says the angle; p[0], p[1]: the pulses of its two ends in seconds, bits: its range in degrees, high: degrees a second at 5 V.
 * The length is the area of the pulse by its height, so it is exact also where the signal of a step is the mean of a pin with PWM. ---- */
enum { CIR_S_AREA = 0, CIR_S_PEAK, CIR_S_PULSE, CIR_S_TARGET, CIR_S_ANGLE, CIR_S_CURRENT, CIR_S_WIDTH, CIR_S_SEEN, CIR_S_MOVES, CIR_S_SIZE };
#define CIR_SERVO_IDLE 0.006
#define CIR_SERVO_MOVES 0.15
static void cir_servoExecute(CirChip* c, const double* x, double time, double dt) {
    const double minus = cir_chipVolts(c, x, 2), signal = cir_chipVolts(c, x, 0) - minus, supply = cir_chipVolts(c, x, 1) - minus;
    double wants, *s;
    if (c->st.n != CIR_S_SIZE) { cir_dAssign(&c->st, CIR_S_SIZE, 0.0); c->st.d[CIR_S_ANGLE] = c->bits / 2.0; c->st.d[CIR_S_TARGET] = -1; c->st.d[CIR_S_SEEN] = -1; }
    s = c->st.d;
    if (s[CIR_S_PULSE] == 0) { if (signal > 0.2) { s[CIR_S_PULSE] = 1; s[CIR_S_AREA] = signal * dt; s[CIR_S_PEAK] = signal; } }
    else if (signal > cir_max(0.2, 0.1 * s[CIR_S_PEAK])) {
        if (s[CIR_S_PULSE] == 1) {
            s[CIR_S_AREA] += signal * dt; s[CIR_S_PEAK] = cir_max(s[CIR_S_PEAK], signal);
            if (s[CIR_S_AREA] > 0.01 * s[CIR_S_PEAK]) s[CIR_S_PULSE] = 2;   /* (longer than any pulse: the line is just high) */
        }
    } else {
        const double width = s[CIR_S_AREA] / s[CIR_S_PEAK];
        /* (a pulse of a servo: 3 V logic is enough; with less than 3.5 V of supply it hears nothing) */
        if (s[CIR_S_PULSE] == 1 && s[CIR_S_PEAK] > 2.0 && width > 3e-4 && width < 4e-3 && supply > 3.5) {
            s[CIR_S_WIDTH] = width; s[CIR_S_SEEN] = time;
            s[CIR_S_TARGET] = c->bits * cir_max(0, cir_min(1, (width - c->p[0]) / (c->p[1] - c->p[0])));
        }
        s[CIR_S_PULSE] = 0;
    }
    s[CIR_S_MOVES] = 0;
    if (s[CIR_S_TARGET] >= 0 && supply > 3.5) {
        const double way = s[CIR_S_TARGET] - s[CIR_S_ANGLE], most = c->high * supply / 5 * dt;
        if (fabs(way) <= most) s[CIR_S_ANGLE] = s[CIR_S_TARGET];
        else { s[CIR_S_ANGLE] += way > 0 ? most : -most; s[CIR_S_MOVES] = 1; }
    }
    /* what it draws follows within a millisecond, and goes with the voltage below 4 V */
    wants = (s[CIR_S_MOVES] != 0 ? CIR_SERVO_MOVES : CIR_SERVO_IDLE) * cir_max(0, cir_min(1, supply / 4));
    s[CIR_S_CURRENT] += (wants - s[CIR_S_CURRENT]) * cir_min(1, dt / 1e-3);
    if (fabs(wants - s[CIR_S_CURRENT]) < 1e-9) s[CIR_S_CURRENT] = wants;
    c->level.d[1] = -s[CIR_S_CURRENT];
    c->level.d[2] = s[CIR_S_CURRENT];
}
/* Nothing in the chip goes on by itself. */
static int cir_chipRests(const CirChip* c) {
    if (c->kind == CIR_C_SERVO) return c->st.n == CIR_S_SIZE && c->st.d[CIR_S_PULSE] != 1 && c->st.d[CIR_S_MOVES] == 0;
    if (c->kind == CIR_C_TEXT) return c->st.n == CIR_T_SIZE && (c->st.d[CIR_T_LOW] == 0 || c->st.d[CIR_T_POWER] == 0);
    return c->kind != CIR_C_MONOSTABLE;
}
