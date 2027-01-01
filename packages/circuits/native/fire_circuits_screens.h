/* A graphic display with the controller SSD1306 (Circuits.GraphicDisplay), eight by eight LEDs with the driver MAX7219 (Circuits.LedMatrix) and a stepper motor (Circuits.Stepper): chips
 * of fire_bridge_circuits.h (CirChip) whose state is in `st`. The first two hear a bus: their own pins, or whole transfers of a simulated one (cir_chipWrite).
 *
 * Included by fire_bridge_circuits.h, everything under the kernel lock. */

/* ---- the display: 128 columns, 64 or (bits) 32 rows of dots. What it is told is commands or data: on the I2C bus the control byte says it (bit 6: data; bit 7: one byte only, then
 * the next control byte), at its pins D/C. The memory has 8 pages of 128 bytes, a byte is eight dots below one another, the lowest bit on top. Moving its picture by itself (the
 * commands 0x26 to 0x2F, 0xA3): sideways the memory of its pages goes round, upwards the lines of the area do; a frame is 54 clocks of 370 kHz per row. It is dark until the program has switched on both the display and its charge pump, as the usual module without a supply of 12 V. ---- */
enum { CIR_O_POWER = 0, CIR_O_VERSION, CIR_O_LOW, CIR_O_MODE, CIR_O_COLUMN, CIR_O_PAGE, CIR_O_COLUMN0, CIR_O_COLUMN1, CIR_O_PAGE0, CIR_O_PAGE1, CIR_O_PAGESTART,
       CIR_O_LINE, CIR_O_OFFSET, CIR_O_MIRROR, CIR_O_FLIP, CIR_O_CONTRAST, CIR_O_INVERT, CIR_O_ALL, CIR_O_ON, CIR_O_PUMP, CIR_O_ROWS,
       CIR_O_COMMAND, CIR_O_WANTS, CIR_O_GOT, CIR_O_ARG, CIR_O_CONTROL = CIR_O_ARG + 6, CIR_O_SHIFT, CIR_O_BITS, CIR_O_SEEN, CIR_O_CURRENT,
       CIR_O_RAM = 40,
       CIR_O_MOVES = CIR_O_RAM + 1024, CIR_O_MOVE, CIR_O_FIRST, CIR_O_LAST, CIR_O_FRAMES, CIR_O_STEP, CIR_O_TOP, CIR_O_AREA, CIR_O_TIME, CIR_O_ROLL, CIR_O_DIVIDE, CIR_O_SIZE };
enum { CIR_ON_CONTROL = 0, CIR_ON_ONE_COMMAND = 1, CIR_ON_ONE_DATA = 2, CIR_ON_COMMANDS = 3, CIR_ON_DATA = 4 };   /* (CONTROL: what the next byte of the I2C bus is) */

/* As it is after its reset; the memory keeps what it has (without its supply: nothing). */
static void cir_oledReset(CirChip* c) {
    double* s = c->st.d;
    int i;
    const double version = s[CIR_O_VERSION], power = s[CIR_O_POWER];
    for (i = 0; i < CIR_O_RAM; i++) s[i] = 0;
    for (i = CIR_O_MOVES; i < CIR_O_SIZE; i++) s[i] = 0;
    s[CIR_O_AREA] = 64; s[CIR_O_DIVIDE] = 1; s[CIR_O_FRAMES] = 5;
    s[CIR_O_POWER] = power; s[CIR_O_VERSION] = version + 1;
    s[CIR_O_MODE] = 2; s[CIR_O_COLUMN1] = 127; s[CIR_O_PAGE1] = 7; s[CIR_O_CONTRAST] = 127; s[CIR_O_ROWS] = 64; s[CIR_O_SEEN] = -1;
}
static void cir_oledBegin(CirChip* c) {
    const double version = c->st.n == CIR_O_SIZE ? c->st.d[CIR_O_VERSION] : 0;
    cir_dAssign(&c->st, CIR_O_SIZE, 0.0);
    c->st.d[CIR_O_VERSION] = version; c->st.d[CIR_O_POWER] = 1;
    cir_oledReset(c);
}
static int cir_oledArguments(int b) {
    if (b == 0x21 || b == 0x22 || b == 0xA3) return 2;
    if (b == 0x26 || b == 0x27) return 6;
    if (b == 0x29 || b == 0x2A) return 5;
    return b == 0x20 || b == 0x23 || b == 0x81 || b == 0x8D || b == 0xA8 || b == 0xD3 || b == 0xD5 || b == 0xD6 || b == 0xD9 || b == 0xDA || b == 0xDB;
}
/* One step of the picture that moves by itself. */
static void cir_oledMove(double* s) {
    const int move = (int)s[CIR_O_MOVE], right = move == 0x26 || move == 0x29;
    int page;
    s[CIR_O_VERSION] += 1;
    for (page = (int)s[CIR_O_FIRST]; page <= (int)s[CIR_O_LAST]; page++) {
        double* row = s + CIR_O_RAM + page * 128;
        const double end = right ? row[127] : row[0];
        memmove(right ? row + 1 : row, right ? row : row + 1, 127 * sizeof *row);
        row[right ? 0 : 127] = end;
    }
    if (move >= 0x29 && s[CIR_O_AREA] >= 1) s[CIR_O_ROLL] = ((int)s[CIR_O_ROLL] + (int)s[CIR_O_STEP]) % (int)s[CIR_O_AREA];
}
static void cir_oledCommand(CirChip* c, int b) {
    double* s = c->st.d;
    int a, n;
    s[CIR_O_VERSION] += 1;
    if (s[CIR_O_WANTS] > s[CIR_O_GOT]) {
        s[CIR_O_ARG + (int)s[CIR_O_GOT]] = b;
        s[CIR_O_GOT] += 1;
        if (s[CIR_O_WANTS] > s[CIR_O_GOT]) return;
        s[CIR_O_WANTS] = s[CIR_O_GOT] = 0;
        a = (int)s[CIR_O_ARG]; n = (int)s[CIR_O_ARG + 1];
        switch ((int)s[CIR_O_COMMAND]) {
            case 0x20: s[CIR_O_MODE] = a & 3; break;
            case 0x21: s[CIR_O_COLUMN] = s[CIR_O_COLUMN0] = a & 127; s[CIR_O_COLUMN1] = n & 127; break;
            case 0x22: s[CIR_O_PAGE] = s[CIR_O_PAGE0] = a & 7; s[CIR_O_PAGE1] = n & 7; break;
            case 0x81: s[CIR_O_CONTRAST] = a; break;
            case 0x8D: s[CIR_O_PUMP] = (a & 4) != 0; break;
            case 0xA8: if ((a & 63) >= 15) s[CIR_O_ROWS] = (a & 63) + 1; break;
            case 0xD3: s[CIR_O_OFFSET] = a & 63; break;
            case 0xD5: s[CIR_O_DIVIDE] = (a & 15) + 1; break;
            case 0xA3: s[CIR_O_TOP] = a & 63; s[CIR_O_AREA] = n & 127; s[CIR_O_ROLL] = 0; break;
            case 0x26: case 0x27: case 0x29: case 0x2A: {
                static const short frames[8] = { 5, 64, 128, 256, 3, 4, 25, 2 };
                s[CIR_O_MOVE] = s[CIR_O_COMMAND];
                s[CIR_O_FIRST] = n & 7; s[CIR_O_LAST] = (int)s[CIR_O_ARG + 3] & 7;
                s[CIR_O_FRAMES] = frames[(int)s[CIR_O_ARG + 2] & 7];
                s[CIR_O_STEP] = (int)s[CIR_O_ARG + 4] & 63;
                s[CIR_O_TIME] = 0;
                break;
            }
            default: break;
        }
        return;
    }
    if (cir_oledArguments(b) > 0) { s[CIR_O_COMMAND] = b; s[CIR_O_WANTS] = cir_oledArguments(b); s[CIR_O_GOT] = 0; return; }
    if (b < 0x20) {
        /* (the place of the page mode: the column in two halves) */
        a = (int)s[CIR_O_PAGESTART];
        a = b < 0x10 ? (a & 0x70) | b : (a & 15) | (b & 7) << 4;
        s[CIR_O_PAGESTART] = a;
        if (s[CIR_O_MODE] >= 2) s[CIR_O_COLUMN] = a;
    }
    else if (b == 0x2E) s[CIR_O_MOVES] = s[CIR_O_ROLL] = 0;
    else if (b == 0x2F) { s[CIR_O_MOVES] = s[CIR_O_MOVE] != 0; s[CIR_O_TIME] = 0; }
    else if (b >= 0x40 && b < 0x80) s[CIR_O_LINE] = b & 63;
    else if (b == 0xA0 || b == 0xA1) s[CIR_O_MIRROR] = b & 1;
    else if (b == 0xA4 || b == 0xA5) s[CIR_O_ALL] = b & 1;
    else if (b == 0xA6 || b == 0xA7) s[CIR_O_INVERT] = b & 1;
    else if (b == 0xAE || b == 0xAF) s[CIR_O_ON] = b & 1;
    else if (b >= 0xB0 && b < 0xB8) { if (s[CIR_O_MODE] >= 2) s[CIR_O_PAGE] = b & 7; }
    else if (b >= 0xC0 && b < 0xD0) s[CIR_O_FLIP] = b >> 3 & 1;
}
static void cir_oledData(CirChip* c, int b) {
    double* s = c->st.d;
    const int mode = (int)s[CIR_O_MODE];
    int column = (int)s[CIR_O_COLUMN], page = (int)s[CIR_O_PAGE], next;
    s[CIR_O_VERSION] += 1;
    s[CIR_O_RAM + page * 128 + column] = b;
    if (mode == 1) {
        next = page == (int)s[CIR_O_PAGE1];
        page = next ? (int)s[CIR_O_PAGE0] : (page + 1) & 7;
        if (next) column = column == (int)s[CIR_O_COLUMN1] ? (int)s[CIR_O_COLUMN0] : (column + 1) & 127;
    } else if (mode == 0) {
        next = column == (int)s[CIR_O_COLUMN1];
        column = next ? (int)s[CIR_O_COLUMN0] : (column + 1) & 127;
        if (next) page = page == (int)s[CIR_O_PAGE1] ? (int)s[CIR_O_PAGE0] : (page + 1) & 7;
    } else column = column == 127 ? (int)s[CIR_O_PAGESTART] : column + 1;
    s[CIR_O_COLUMN] = column; s[CIR_O_PAGE] = page;
}
/* A byte of the I2C bus. */
static void cir_oledPort(CirChip* c, int b) {
    double* s = c->st.d;
    const int control = (int)s[CIR_O_CONTROL];
    if (control == CIR_ON_CONTROL) { s[CIR_O_CONTROL] = b & 128 ? (b & 64 ? CIR_ON_ONE_DATA : CIR_ON_ONE_COMMAND) : b & 64 ? CIR_ON_DATA : CIR_ON_COMMANDS; return; }
    if (control == CIR_ON_ONE_DATA || control == CIR_ON_DATA) cir_oledData(c, b); else cir_oledCommand(c, b);
    if (control <= CIR_ON_ONE_DATA) s[CIR_O_CONTROL] = CIR_ON_CONTROL;
}
static int cir_oledRows(const CirChip* c) { return c->bits == 32 ? 32 : 64; }
static int cir_oledLit(const CirChip* c) { const double* s = c->st.d; return c->st.n == CIR_O_SIZE && s[CIR_O_POWER] != 0 && s[CIR_O_ON] != 0 && s[CIR_O_PUMP] != 0; }
/* The dot at a place of the glass, upright as the usual modules are when the program has turned columns and rows round (0xA1, 0xC8). */
static int cir_oledDot(const CirChip* c, int row, int column) {
    const double* s = c->st.d;
    const int all = cir_oledRows(c), at = s[CIR_O_MIRROR] != 0 ? column : 127 - column, top = (int)s[CIR_O_TOP], area = (int)s[CIR_O_AREA];
    int ram, dot, line = s[CIR_O_FLIP] != 0 ? row : all - 1 - row;
    if (line >= (int)s[CIR_O_ROWS]) return 0;
    if (s[CIR_O_ALL] != 0) return 1;
    if (s[CIR_O_ROLL] != 0 && line >= top && line < top + area) line = top + (line - top + (int)s[CIR_O_ROLL]) % area;
    ram = (line + (int)s[CIR_O_LINE] + (int)s[CIR_O_OFFSET]) & 63;
    dot = (int)s[CIR_O_RAM + (ram >> 3) * 128 + at] >> (ram & 7) & 1;
    return s[CIR_O_INVERT] != 0 ? !dot : dot;
}
/* The pins: VCC, GND, then (not flags 1: at the I2C bus) SCK, SDA, RES, DC, CS. */
static void cir_oledExecute(CirChip* c, const double* x, double dt) {
    const double minus = cir_chipVolts(c, x, 1), supply = cir_chipVolts(c, x, 0) - minus, high = minus + cir_min(2.2, supply / 2);
    double* s;
    int fresh = c->st.n != CIR_O_SIZE;
    if (fresh) cir_oledBegin(c);
    s = c->st.d;
    if (supply < 1.8) {
        if (s[CIR_O_POWER] != 0) {
            s[CIR_O_LOW] += dt;
            if (fresh || s[CIR_O_LOW] > 1e-3) { cir_oledBegin(c); s = c->st.d; s[CIR_O_POWER] = 0; }
        }
    } else {
        if (s[CIR_O_POWER] == 0) { cir_oledBegin(c); s = c->st.d; fresh = 1; }
        s[CIR_O_LOW] = 0;
        if (c->node.n >= 7) {
            const int clock = cir_chipVolts(c, x, 2) > high, chosen = cir_chipVolts(c, x, 6) <= high;
            if (fresh) { c->lastClock = clock; c->lastLoad = !chosen; }
            if (cir_chipVolts(c, x, 4) <= high) { if (s[CIR_O_BITS] >= 0) cir_oledReset(c); s[CIR_O_BITS] = -1; }   /* (-1: held in its reset) */
            else if (s[CIR_O_BITS] < 0 || (!chosen && c->lastLoad)) s[CIR_O_BITS] = s[CIR_O_SHIFT] = 0;
            else if (clock && !c->lastClock) {
                /* (the pin is let go in the step in which its last clock came: that one counts) */
                s[CIR_O_SHIFT] = ((int)s[CIR_O_SHIFT] << 1 | (cir_chipVolts(c, x, 3) > high)) & 255;
                s[CIR_O_BITS] += 1;
                if (s[CIR_O_BITS] == 8) {
                    const int b = (int)s[CIR_O_SHIFT];
                    s[CIR_O_BITS] = 0;
                    if (cir_chipVolts(c, x, 5) > high) cir_oledData(c, b); else cir_oledCommand(c, b);
                }
            }
            c->lastClock = clock; c->lastLoad = !chosen;
        }
    }
    if (s[CIR_O_MOVES] != 0 && s[CIR_O_POWER] != 0) {
        const double every = s[CIR_O_FRAMES] * s[CIR_O_DIVIDE] * 54 * s[CIR_O_ROWS] / 370e3;
        s[CIR_O_TIME] += dt;
        while (s[CIR_O_TIME] >= every) { s[CIR_O_TIME] -= every; cir_oledMove(s); }
    }
    /* what it draws: 0.4 mA, and up to 24 mA with all dots at full contrast */
    if (s[CIR_O_SEEN] != s[CIR_O_VERSION]) {
        int row, column, on = 0;
        s[CIR_O_SEEN] = s[CIR_O_VERSION];
        if (cir_oledLit(c)) for (row = 0; row < cir_oledRows(c); row++) for (column = 0; column < 128; column++) on += cir_oledDot(c, row, column);
        s[CIR_O_CURRENT] = s[CIR_O_POWER] == 0 ? 0 : 4e-4 + 2.4e-2 * on / 8192 * (s[CIR_O_CONTRAST] + 1) / 256;
    }
    c->level.d[0] = -s[CIR_O_CURRENT] * cir_max(0, cir_min(1, supply / 1.8));
    c->level.d[1] = -c->level.d[0];
}

/* ---- the LEDs: `bits` drivers one after the other, the first one - it is next to the program - on the right, as on the usual boards with four of them. Each has 16 bits of a shift
 * register, and takes them - bits 8 to 11 which register, 0 to 7 its byte - when CS rises. The registers 1 to 8 are the rows from the top, their highest bit on the left; 9 the
 * decoder for digits, 10 how bright, 11 how many rows, 12 on, 15 the test. The pins: VCC, GND, DIN, CS, CLK, DOUT; flags 1: at the SPI bus, VCC and GND alone. ---- */
enum { CIR_M_POWER = 0, CIR_M_VERSION, CIR_M_LOW, CIR_M_SEEN, CIR_M_CURRENT, CIR_M_REGISTERS = 8, CIR_M_EACH = 17 };   /* (EACH: the 16 registers and the shift register of a driver) */
static size_t cir_matrixSize(const CirChip* c) { return (size_t)(CIR_M_REGISTERS + CIR_M_EACH * c->bits); }
static double* cir_matrixDriver(const CirChip* c, int k) { return c->st.d + CIR_M_REGISTERS + CIR_M_EACH * k; }
static void cir_matrixBegin(CirChip* c) {
    const double version = c->st.n == cir_matrixSize(c) ? c->st.d[CIR_M_VERSION] : 0;
    cir_dAssign(&c->st, cir_matrixSize(c), 0.0);
    c->st.d[CIR_M_VERSION] = version + 1; c->st.d[CIR_M_POWER] = 1;
}
static void cir_matrixBit(CirChip* c, int bit) {
    int k;
    for (k = 0; k < c->bits; k++) {
        double* word = cir_matrixDriver(c, k) + 16;
        const int w = (int)*word;
        *word = (w << 1 | bit) & 0xFFFF;
        bit = w >> 15 & 1;
    }
}
static void cir_matrixLatch(CirChip* c) {
    int k;
    for (k = 0; k < c->bits; k++) {
        double* d = cir_matrixDriver(c, k);
        const int w = (int)d[16];
        d[w >> 8 & 15] = w & 255;
    }
    c->st.d[CIR_M_VERSION] += 1;
}
/* The eight LEDs of a row of a driver. */
static int cir_matrixRow(const CirChip* c, int k, int row) {
    static const unsigned char digits[16] = { 0x7E, 0x30, 0x6D, 0x79, 0x33, 0x5B, 0x5F, 0x70, 0x7F, 0x7B, 0x01, 0x4F, 0x37, 0x0E, 0x67, 0x00 };
    const double* d = cir_matrixDriver(c, k);
    int b;
    if (c->st.d[CIR_M_POWER] == 0) return 0;
    if ((int)d[15] & 1) return 255;
    if (!((int)d[12] & 1) || row > ((int)d[11] & 7)) return 0;
    b = (int)d[1 + row];
    return (int)d[9] >> row & 1 ? digits[b & 15] | (b & 128) : b;
}
/* How bright its LEDs are, 0 to 1. */
static double cir_matrixBright(const CirChip* c, int k) { const double* d = cir_matrixDriver(c, k); return (int)d[15] & 1 ? 1 : (2 * ((int)d[10] & 15) + 1) / 32.0; }
static void cir_matrixExecute(CirChip* c, const double* x, double dt) {
    const double minus = cir_chipVolts(c, x, 1), supply = cir_chipVolts(c, x, 0) - minus, high = minus + cir_min(2.2, supply / 2);
    double* s;
    int fresh = c->st.n != cir_matrixSize(c);
    if (fresh) cir_matrixBegin(c);
    s = c->st.d;
    if (supply < 2.7) {
        if (s[CIR_M_POWER] != 0) {
            s[CIR_M_LOW] += dt;
            if (fresh || s[CIR_M_LOW] > 1e-3) { cir_matrixBegin(c); s = c->st.d; s[CIR_M_POWER] = 0; }
        }
    } else {
        if (s[CIR_M_POWER] == 0) { cir_matrixBegin(c); s = c->st.d; fresh = 1; }
        s[CIR_M_LOW] = 0;
        if (c->node.n >= 6) {
            const int clock = cir_chipVolts(c, x, 4) > high, up = cir_chipVolts(c, x, 3) > high;
            if (fresh) { c->lastClock = clock; c->lastLoad = up; }
            if (clock && !c->lastClock) cir_matrixBit(c, cir_chipVolts(c, x, 2) > high);
            if (up && !c->lastLoad) cir_matrixLatch(c);
            /* (its last bit comes out with the falling clock) */
            if (!clock) c->val.d[5] = (int)cir_matrixDriver(c, c->bits - 1)[16] >> 15 & 1;
            c->lastClock = clock; c->lastLoad = up;
            c->high = supply;
        }
    }
    if (c->node.n >= 6 && s[CIR_M_POWER] == 0) c->val.d[5] = 0;
    /* what it draws: 8 mA a driver, and 320 mA with all its LEDs at full brightness */
    if (s[CIR_M_SEEN] != s[CIR_M_VERSION]) {
        double amps = 0;
        int k, row, i;
        s[CIR_M_SEEN] = s[CIR_M_VERSION];
        for (k = 0; k < c->bits && s[CIR_M_POWER] != 0; k++) {
            int on = 0;
            for (row = 0; row < 8; row++) for (i = 0; i < 8; i++) on += cir_matrixRow(c, k, row) >> i & 1;
            amps += 0.008 + 0.32 * on / 64 * cir_matrixBright(c, k);
        }
        s[CIR_M_CURRENT] = amps;
    }
    c->level.d[0] = -s[CIR_M_CURRENT] * cir_max(0, cir_min(1, supply / 2.7));
    c->level.d[1] = -c->level.d[0];
}

/* Bytes of a bus for the chip; `first`, `last`: with them a transfer begins or ends. */
static int cir_chipHears(const CirChip* c) { return c->kind == CIR_C_TEXT || c->kind == CIR_C_GRAPHIC || c->kind == CIR_C_MATRIX; }
static void cir_chipWrite(CirChip* c, const uint8_t* bytes, size_t n, int first, int last) {
    size_t i;
    int k;
    if (c->kind == CIR_C_TEXT) { for (i = 0; i < n; i++) cir_textPort(c, bytes[i]); return; }
    /* (before the first step nobody knows whether it has a supply: the bytes count) */
    if (c->kind == CIR_C_GRAPHIC) {
        if (c->st.n != CIR_O_SIZE) cir_oledBegin(c);
        if (c->st.d[CIR_O_POWER] == 0) return;
        if (first) c->st.d[CIR_O_CONTROL] = CIR_ON_CONTROL;
        for (i = 0; i < n; i++) cir_oledPort(c, bytes[i]);
    } else if (c->kind == CIR_C_MATRIX) {
        if (c->st.n != cir_matrixSize(c)) cir_matrixBegin(c);
        if (c->st.d[CIR_M_POWER] == 0) return;
        for (i = 0; i < n; i++) for (k = 7; k >= 0; k--) cir_matrixBit(c, bytes[i] >> k & 1);
        if (last) cir_matrixLatch(c);
    }
}
/* The dots it shows, row by row, eight in a byte, the left one highest: how many bytes (-1: it has no picture, or `room` is too small). */
static int64_t cir_chipPicture(const CirChip* c, uint8_t* into, size_t room) {
    int row, k, i;
    if (c->kind == CIR_C_GRAPHIC) {
        const int rows = cir_oledRows(c), lit = cir_oledLit(c);
        if (room < (size_t)rows * 16) return -1;
        for (row = 0; row < rows; row++) for (k = 0; k < 16; k++) {
            int b = 0;
            if (lit) for (i = 0; i < 8; i++) b = b << 1 | cir_oledDot(c, row, 8 * k + i);
            into[16 * row + k] = (uint8_t)b;
        }
        return rows * 16;
    }
    if (c->kind == CIR_C_MATRIX) {
        const int there = c->st.n == cir_matrixSize(c);
        if (room < (size_t)c->bits * 8) return -1;
        for (row = 0; row < 8; row++) for (k = 0; k < c->bits; k++) into[row * c->bits + k] = (uint8_t)(there ? cir_matrixRow(c, c->bits - 1 - k, row) : 0);
        return c->bits * 8;
    }
    return -1;
}

/* ---- a stepper motor: the chip reads the voltages at the resistances of its windings - pairs of pins, two (a motor with four wires) or four (with five or six: half windings on the
 * same two poles) - and turns its rotor. p[0]: the voltage at a winding with the rated current, high: the most full steps a second it can follow. The rotor goes towards the field of the
 * two poles, the faster the stronger it pulls: a field that is more than two steps ahead pulls it back - the step is lost. Without a current it stays. ---- */
enum { CIR_P_AT = 0, CIR_P_MOVES, CIR_P_FORCE, CIR_P_X, CIR_P_Y, CIR_P_SIZE };
static void cir_stepperExecute(CirChip* c, const double* x, double dt) {
    double pole[2], *s, field, force, pull, way, left;
    int k, rounds;
    if (c->st.n != CIR_P_SIZE) cir_dAssign(&c->st, CIR_P_SIZE, 0.0);
    s = c->st.d;
    for (k = 0; k < 2; k++) {
        pole[k] = cir_chipVolts(c, x, (size_t)(2 * k)) - cir_chipVolts(c, x, (size_t)(2 * k + 1));
        if (c->node.n >= 8) pole[k] -= cir_chipVolts(c, x, (size_t)(4 + 2 * k)) - cir_chipVolts(c, x, (size_t)(5 + 2 * k));
        pole[k] /= c->p[0];
    }
    s[CIR_P_X] = pole[0]; s[CIR_P_Y] = pole[1];
    force = cir_min(1, sqrt(pole[0] * pole[0] + pole[1] * pole[1]));
    s[CIR_P_FORCE] = force;
    s[CIR_P_MOVES] = 0;
    if (force < 0.2) return;
    field = atan2(pole[1], pole[0]);
    rounds = (int)cir_min(200, dt * c->high * 4) + 1;
    for (k = 0; k < rounds; k++) {
        way = field - s[CIR_P_AT] * 1.5707963267948966;
        way -= 6.283185307179586 * floor(way / 6.283185307179586 + 0.5);
        left = way / 1.5707963267948966;
        if (fabs(left) < 1e-3) { s[CIR_P_AT] += left; return; }
        pull = sin(way) * force * c->high * dt / rounds;
        if (fabs(fabs(way) - 3.141592653589793) < 1e-6) return;   /* (right between two ways: it stays) */
        s[CIR_P_AT] += fabs(pull) > fabs(left) ? left : pull;
        s[CIR_P_MOVES] = 1;
    }
}
static int cir_screenRests(const CirChip* c) {
    if (c->kind == CIR_C_GRAPHIC) return c->st.n == CIR_O_SIZE && (c->st.d[CIR_O_LOW] == 0 || c->st.d[CIR_O_POWER] == 0);
    if (c->kind == CIR_C_MATRIX) return c->st.n == cir_matrixSize(c) && (c->st.d[CIR_M_LOW] == 0 || c->st.d[CIR_M_POWER] == 0);
    return c->st.n == CIR_P_SIZE && c->st.d[CIR_P_MOVES] == 0;
}
/* Nothing in the chip goes on by itself. */
static int cir_chipRests(const CirChip* c) {
    if (c->kind == CIR_C_SERVO) return c->st.n == CIR_S_SIZE && c->st.d[CIR_S_PULSE] != 1 && c->st.d[CIR_S_MOVES] == 0;
    if (c->kind == CIR_C_TEXT) return c->st.n == CIR_T_SIZE && (c->st.d[CIR_T_LOW] == 0 || c->st.d[CIR_T_POWER] == 0);
    if (c->kind >= CIR_C_GRAPHIC && c->kind <= CIR_C_STEPPER) return cir_screenRests(c);
    return c->kind != CIR_C_MONOSTABLE;
}
