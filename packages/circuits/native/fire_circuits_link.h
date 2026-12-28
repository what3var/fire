/* The pins of a program at a circuit (docs/spec/SIM_OUTPUT.md, "Die Zeit"): what the program under the debugger of the editor does with the lines of its simulated GPIO chip comes as records
 * with a time (native/abi/fire_pkg_abi.h: FIRE_SIM_RECORD), and the circuit follows - every change at its own moment of the simulated time.
 *
 * A link belongs to one circuit. It has the pins (which line, the supply, the resistors of the board), the records that are still to come and the clock: the circuit runs on the time of
 * the program - the clock of the machine without the time the program stood -, a little behind it (`lag`) and never past the moment up to which every record is here (`known`). It stands
 * where the program stands. A pin is a resistance and a source at its node (CIR_NL_LINE) whose numbers change with the program; the plan stays as it is.
 *
 * What the circuit does with the pin goes back to the program (cir_linkSense): the level at an input - high above 55 % of the supply, low below 45 % -, whether anything outside of
 * the chip holds it at all, and the number of a converter at an analog input; as records with the time of the program too, which wait in the link until they are fetched (LinkFetch).
 *
 * The buses are pins too: an output of a converter is a source whose voltage is the number the program wrote into its register, the outputs of a shift register at the SPI device are
 * the bits of the last bytes sent (a chain of up to four), and the inputs of one that reads are inputs like any other - the bridge of spi answers with their levels. A display at one of
 * the buses is a chip of the plan that gets every transfer to it, all its bytes.
 *
 * A circuit with chips or gates looks at its pins once a step: a pin that changes again within one step - the clock of a display - waits for the next one, and what the program did
 * after that with it, as long as the circuit is less than CIR_LATE behind.
 *
 * Included by fire_bridge_circuits.h, everything under the kernel lock. */

/* (the numbers of native/abi/fire_pkg_abi.h: a native program has them without that header) */
enum { CIR_REC = 24, CIR_REC_LINE = 1, CIR_REC_TIME = 2, CIR_REC_HALT = 3, CIR_REC_GO = 4, CIR_REC_END = 5, CIR_REC_INPUT = 6, CIR_REC_VALUE = 7,
       CIR_REC_REGISTER = 8, CIR_REC_BYTES = 9, CIR_REC_WRITTEN = 11 };
#define CIR_LATE 0.02
enum { CIR_IN_HIGH = 1, CIR_IN_OPEN = 2, CIR_IN_AGAINST = 4, CIR_IN_NONE = 128 };   /* what a pin was told: NONE - an output nothing works against */
enum { CIR_PIN_UNSET = 0, CIR_PIN_INPUT = 1, CIR_PIN_OUTPUT = 2, CIR_PIN_DRAIN = 3, CIR_PIN_PWM = 4 };
enum { CIR_AT_PIN = 0, CIR_AT_ADC = 1, CIR_AT_DAC = 2, CIR_AT_SENT = 3, CIR_AT_ANSWER = 4, CIR_AT_CHIP = 5 };   /* what a CirLinkPin is: a line of the chip; on a bus: a measured input, an analog output, a bit of the bytes sent, one of the answer, a chip that hears whole transfers (a display) */
enum { CIR_ON_I2C = 1, CIR_ON_SPI = 2 };   /* the devices of the records (0: the GPIO chip) */

typedef struct CirLinkPin {
    int kind;                       /* CIR_AT_* */
    int device, line;               /* (-1: this place is free) */
    double supply, rout, pull;      /* volts, ohms of the output, ohms of the pull resistors in the chip */
    double fixedUp, fixedDown;      /* siemens of the resistors of the board */
    int mode, out, pullKind;        /* as the program set it up (the last record that was put to the circuit) */
    double hz, duty, since;         /* PWM; when its first period began */
    int nl;                         /* its part in the plan (-1: none) */
    int bits;                       /* of a converter (`line` its address, `channel`; `supply` the voltage of its largest number) */
    int number, highByte;           /* its output: the number, and the first byte of the next one */
    int channel;
    int chip;                       /* a display: its chip in the plan (-1: none) */
    int turned;                     /* its level has changed since the last step */
    int high, told;                 /* the level with its hysteresis (-1: not known yet); what the program was told last (-1: nothing) */
    int stale;                      /* the circuit has changed since `open` was looked up */
    int open;                       /* nothing outside of the chip holds it */
    double looked;                  /* when that was looked at, and when a converter gave its last number */
} CirLinkPin;
typedef struct CirLinkEvent {
    double at;                      /* seconds of the time of the program */
    double wall;                    /* HALT, GO, TIME: the clock of the machine */
    int kind, device, line, mode, out, pull;
    double hz, duty;
    uint32_t value;                 /* REGISTER: the byte; BYTES: the last four */
    uint8_t bytes[8];               /* WRITTEN: `mode` of them */
} CirLinkEvent;
struct CirLink {
    CIR_VEC(CirLinkPin) pins;
    CIR_VEC(uint8_t) out;           /* the records for the program that nobody has fetched yet */
    CirD work, inverse;             /* (scratch: cir_linkOutside) */
    CIR_VEC(CirLinkEvent) queue;    /* in the order they came; from `head` on */
    size_t head;
    int on;                         /* a program is there (from the first TIME to END) */
    int halted;                     /* the circuit has reached the place where the program stands */
    int runOn;                      /* it runs on while the program stands */
    int moved;                      /* a pin changed and no step has seen it */
    int behind;                     /* a change has waited for its step (cir_linkWaits), and what came after it is not through yet */
    int waiting;                    /* the number of a converter is held back (cir_linkSense) */
    double offset;                  /* clock of the machine - time of the program */
    double known;                   /* clock of the machine: every record up to here is in the queue */
    double lag;
    double at;                      /* the time of the program the circuit has reached */
    double extra;                   /* seconds to simulate although the program stands */
    double lastWall;
    int64_t taken, late;            /* records put to the circuit; those that came after their moment had passed */
    double latest;                  /* the most a record came too late (seconds) */
};

static void cir_linkFree(struct CirLink* l) { if (l) { CIR_FREE(l->pins); CIR_FREE(l->queue); CIR_FREE(l->out); CIR_FREE(l->work); CIR_FREE(l->inverse); free(l); } }
static void cir_linkUnset(CirLinkPin* q) { q->mode = CIR_PIN_UNSET; q->out = q->pullKind = 0; q->hz = q->duty = q->since = 0; q->high = q->told = -1; q->looked = -1; q->number = q->highByte = 0; }
/* ... of a program that begins: what is on a bus has no direction to set up. */
static void cir_linkBegin(CirLinkPin* q) {
    cir_linkUnset(q);
    if (q->kind == CIR_AT_DAC || q->kind == CIR_AT_SENT) q->mode = CIR_PIN_OUTPUT;
    else if (q->kind == CIR_AT_ANSWER) q->mode = CIR_PIN_INPUT;
}
static int cir_linkChanges(int kind) { return kind == CIR_REC_LINE || kind == CIR_REC_REGISTER || kind == CIR_REC_BYTES || kind == CIR_REC_WRITTEN; }

/* The share of the time from `a` on, `dt` long, in which the PWM of the pin is high (exact for every length of its period). */
static double cir_linkHigh(double x, double duty) { double whole = floor(x), rest = x - whole; return whole * duty + cir_min(rest, duty); }
static double cir_linkShare(const CirLinkPin* q, double a, double dt) {
    double x0 = (a - q->since) * q->hz, x1 = (a + dt - q->since) * q->hz, share;
    if (q->duty <= 0) return 0;
    if (q->duty >= 1 || !(x1 > x0)) return q->duty;
    if (x0 < 0) x0 = 0;
    share = (cir_linkHigh(x1, q->duty) - cir_linkHigh(x0, q->duty)) / (x1 - x0);
    return share < 0 ? 0 : share > 1 ? 1 : share;
}
/* What the pin is in the circuit for the step from `a` on: a conductance and the current it drives at 0 V. */
static void cir_linkPut(CirPlan* p, const CirLinkPin* q, double a) {   /* (another conductance or current than before: the circuit is not at rest) */
    double g = 1e-9 + q->fixedUp + q->fixedDown, i = q->fixedUp * q->supply;   /* (1 GOhm: what an open input leaks) */
    CirNonlinear* e;
    if (q->nl < 0 || (size_t)q->nl >= p->nonlinear.n) return;
    if (q->mode == CIR_PIN_OUTPUT || q->mode == CIR_PIN_PWM || (q->mode == CIR_PIN_DRAIN && !q->out)) {
        double high = q->kind == CIR_AT_DAC ? q->number / (double)(((int64_t)1 << q->bits) - 1) : q->mode == CIR_PIN_PWM ? cir_linkShare(q, a, p->dt) : q->mode == CIR_PIN_OUTPUT && q->out ? 1 : 0;
        g += 1 / q->rout; i += high * q->supply / q->rout;
    } else if (q->mode != CIR_PIN_UNSET && q->pullKind != 0) {
        g += 1 / q->pull;
        if (q->pullKind == 1) i += q->supply / q->pull;
    }
    e = &p->nonlinear.d[q->nl];
    if (e->st[0] == g && e->st[1] == i) return;
    e->st[0] = g; e->st[1] = i;
    p->quiet = 0;
}
/* The conductance everything else in the circuit has at the node of a pin: from its row of the inverse of the matrix (one solution with 1 A into the node), without what the chip
 * itself has there. */
static double cir_linkOutside(CirPlan* p, const CirLinkPin* q) {
    struct CirLink* l = p->link;
    const double* m = p->m.d;
    const int n = p->size, node = p->nonlinear.d[q->nl].node[0];
    double z, own = 1e-9 + (q->mode != CIR_PIN_UNSET && q->pullKind != 0 ? 1 / q->pull : 0);
    int i, e;
    if (node < 0) return 1;
    CIR_RESERVE(l->work, (size_t)n); CIR_RESERVE(l->inverse, (size_t)n);
    for (i = 0; i < n; i++) {
        double s = p->perm.d[i] == node ? 1 : 0;
        for (e = p->lStart.d[i]; e < p->lStart.d[i + 1]; e++) s -= m[p->lIdx.d[e]] * l->work.d[p->lCol.d[e]];
        l->work.d[i] = s;
    }
    for (i = n - 1; i >= node; i--) {
        double s = l->work.d[i];
        for (e = p->uStart.d[i]; e < p->uStart.d[i + 1]; e++) s -= m[p->uIdx.d[e]] * l->inverse.d[p->uCol.d[e]];
        l->inverse.d[i] = s / m[p->diag.d[i]];
    }
    z = l->inverse.d[node];
    return z > 0 ? 1 / z - own : 1;
}
static void cir_put32(uint8_t* b, uint32_t v) { b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); b[2] = (uint8_t)(v >> 16); b[3] = (uint8_t)(v >> 24); }
/* A record for the program. (Nobody fetches them, or not fast enough: the newest one of a pin takes the place of the one before.) */
static void cir_linkSay(struct CirLink* l, int kind, const CirLinkPin* q, int flags, uint32_t value) {
    uint8_t r[CIR_REC];
    int64_t at = (int64_t)(l->at * 1e6 + 0.5);
    size_t i;
    memset(r, 0, sizeof r);
    r[0] = (uint8_t)kind; r[1] = (uint8_t)q->device; r[2] = (uint8_t)q->line; r[3] = (uint8_t)q->channel; r[4] = (uint8_t)flags;
    cir_put32(r + 8, (uint32_t)at); cir_put32(r + 12, (uint32_t)((uint64_t)at >> 32));
    cir_put32(r + 16, value);
    if (l->out.n >= 512 * CIR_REC)
        for (i = l->out.n; i >= CIR_REC; i -= CIR_REC)
            if (memcmp(l->out.d + i - CIR_REC, r, 4) == 0) { memcpy(l->out.d + i - CIR_REC, r, sizeof r); return; }
    for (i = 0; i < sizeof r; i++) CIR_PUSH(l->out, r[i]);
}
/* After a step: what the program has to hear of its pins. */
static void cir_linkSense(CirPlan* p) {
    struct CirLink* l = p->link;
    size_t k;
    l->waiting = 0;
    for (k = 0; k < l->pins.n; k++) {
        CirLinkPin* q = &l->pins.d[k];
        double v;
        int was = q->high, state;
        if (q->nl < 0 || (size_t)q->nl >= p->nonlinear.n) continue;
        v = cir_node(p, p->nonlinear.d[q->nl].node[0]) / q->supply;
        if (q->kind == CIR_AT_DAC) { q->told = CIR_IN_NONE; continue; }
        if (q->kind == CIR_AT_ADC) {
            /* (as Circuits.I2cAdc; a hundred numbers a second at most) */
            double full = (double)(((int64_t)1 << q->bits) - 1);
            int code = (int)floor(cir_max(0, cir_min(1, v)) * full + 0.5);
            if (code == q->told) continue;
            if (q->told >= 0 && l->at - q->looked < 0.01 && l->at >= q->looked) { l->waiting = 1; continue; }
            q->told = code; q->looked = l->at;
            cir_linkSay(l, CIR_REC_VALUE, q, q->bits, (uint32_t)code);
            continue;
        }
        if (q->mode == CIR_PIN_PWM) { q->told = CIR_IN_NONE; continue; }
        q->high = v > 0.55 ? 1 : v < 0.45 ? 0 : was >= 0 ? was : v >= 0.5;
        if (q->mode == CIR_PIN_OUTPUT || (q->mode == CIR_PIN_DRAIN && !q->out)) {
            /* (the circuit is stronger than the output: a short circuit, or a load it has to charge) */
            int out = q->mode == CIR_PIN_OUTPUT && q->out;
            state = q->high != out ? CIR_IN_AGAINST | q->high : CIR_IN_NONE;
        } else {
            if (p->quiet == 0) q->stale = 1;
            if (q->stale) l->waiting = 1;
            if (q->high != was || q->told < 0 || (q->stale && (l->at - q->looked >= 0.001 || l->at < q->looked))) {
                q->looked = l->at;
                q->stale = 0;
                q->open = cir_linkOutside(p, q) < 1e-7;   /* (more than 10 MOhm: nothing a pin would notice) */
            }
            state = q->high | (q->open ? CIR_IN_OPEN : 0);
        }
        if (state == q->told) continue;
        if (q->kind == CIR_AT_SENT) { q->told = state; continue; }   /* (a program hears nothing of its shift register) */
        if (state != CIR_IN_NONE || (q->told >= 0 && q->told != CIR_IN_NONE && (q->told & CIR_IN_AGAINST))) cir_linkSay(l, CIR_REC_INPUT, q, state == CIR_IN_NONE ? q->high : state & 127, 0);
        q->told = state;
    }
}
static void cir_linkTake(CirPlan* p, const CirLinkEvent* e) {
    struct CirLink* l = p->link;
    size_t k;
    l->taken++;
    if (!l->behind && l->at - e->at > 1e-3) { l->late++; if (l->at - e->at > l->latest) l->latest = l->at - e->at; }
    for (k = 0; k < l->pins.n; k++) {
        CirLinkPin* q = &l->pins.d[k];
        if (q->device != e->device) continue;
        if (e->kind == CIR_REC_BYTES) {
            int bit = (int)(e->value >> (q->line & 31) & 1);
            if (q->kind == CIR_AT_SENT && bit != q->out) { q->out = bit; q->told = -1; l->moved = 1; }
            continue;
        }
        if (q->line != e->line) continue;
        if (e->kind == CIR_REC_REGISTER) {
            /* (as the inputs: one register for a channel, or two - the number counts when the second one has come) */
            int number = (int)e->value;
            if (q->kind != CIR_AT_DAC) continue;
            if (q->bits > 8) {
                if (e->mode == 2 * q->channel) q->highByte = number;
                if (e->mode != 2 * q->channel + 1) continue;
                number |= q->highByte << 8;
            } else if (e->mode != q->channel) continue;
            number &= (1 << q->bits) - 1;
            if (number != q->number) { q->number = number; l->moved = 1; }
            continue;
        }
        if (e->kind == CIR_REC_WRITTEN) {
            if (q->kind != CIR_AT_CHIP || q->chip < 0 || (size_t)q->chip >= p->chips.n || !cir_chipHears(&p->chips.d[q->chip])) continue;
            cir_chipWrite(&p->chips.d[q->chip], e->bytes, (size_t)(e->mode < 8 ? e->mode : 8), (int)e->value & 1, (int)e->value & 2);
            l->moved = 1;
            continue;
        }
        if (q->kind != CIR_AT_PIN) continue;
        if (e->mode != q->mode || e->out != q->out) q->turned = 1;
        if (e->mode == CIR_PIN_PWM && (q->mode != CIR_PIN_PWM || q->hz != e->hz)) q->since = e->at;
        if (q->mode != e->mode || q->pullKind != e->pull) q->told = -1;
        q->mode = e->mode; q->out = e->out; q->pullKind = e->pull; q->hz = e->hz; q->duty = e->duty;
        l->moved = 1;
    }
}
/* The record changes a pin the circuit has not seen since its last change. */
static int cir_linkWaits(const CirPlan* p, const CirLinkEvent* e) {
    const struct CirLink* l = p->link;
    size_t k;
    if (e->kind != CIR_REC_LINE || (p->chips.n == 0 && p->gates.n == 0) || l->at - e->at > CIR_LATE) return 0;
    for (k = 0; k < l->pins.n; k++) {
        const CirLinkPin* q = &l->pins.d[k];
        if (q->kind == CIR_AT_PIN && q->device == e->device && q->line == e->line && q->turned && (q->mode != e->mode || q->out != e->out)) return 1;
    }
    return 0;
}
/* One step of the plan with the pins as they are at its start; `counts`: the time of the program goes with it. */
static void cir_linkStep(CirPlan* p, int counts) {
    struct CirLink* l = p->link;
    size_t k;
    double was = p->time;
    if (l->moved) p->quiet = 0;
    for (k = 0; k < l->pins.n; k++) { cir_linkPut(p, &l->pins.d[k], l->at); l->pins.d[k].turned = 0; }
    cir_stepHeld(p);
    l->moved = 0;
    if (counts) l->at += p->time - was;
    if (l->on && (p->quiet < CIR_REST || l->waiting)) cir_linkSense(p);
}
/* Nothing moves, and no pin switches by itself. */
static int cir_linkResting(const CirPlan* p) {
    const struct CirLink* l = p->link;
    size_t k;
    if (p->quiet < CIR_REST || l->moved || l->waiting) return 0;
    for (k = 0; k < l->pins.n; k++) if (l->pins.d[k].mode == CIR_PIN_PWM) return 0;
    return 1;
}
/* The circuit up to the time `until` of the program (as far as it may), for at most `budget` seconds of the clock of the machine (0: no limit); the steps it did. `*more`: there is more to do. */
static int64_t cir_linkAdvance(CirPlan* p, double until, double budget, int* more) {
    struct CirLink* l = p->link;
    double begun = budget > 0 ? cir_wallSeconds() : 0;
    int64_t ran = 0;
    size_t k;
    *more = 0;
    while (p->compiled) {
        const double half = p->dt * 0.5;
        int counts = 1;
        /* the records whose moment has come (the nearest step) */
        while (l->head < l->queue.n) {
            const CirLinkEvent* e = &l->queue.d[l->head];
            if (l->halted ? cir_linkChanges(e->kind) : e->at > l->at + half) { l->behind = 0; break; }
            if (l->on && cir_linkWaits(p, e)) { l->behind = 1; break; }
            if (cir_linkChanges(e->kind)) cir_linkTake(p, e);
            else if (e->kind == CIR_REC_HALT) l->halted = 1;
            else if (e->kind == CIR_REC_END) { l->on = 0; l->halted = 0; l->extra = 0; }
            else {
                if (e->kind == CIR_REC_TIME) {
                    /* (another program, before the circuit had reached the end of the last one) */
                    for (k = 0; k < l->pins.n; k++) cir_linkBegin(&l->pins.d[k]);
                    l->on = 1; l->at = e->at; l->moved = 1; l->taken = l->late = 0; l->latest = 0;
                }
                l->halted = 0; l->extra = 0; l->offset = e->wall - e->at; if (e->at > l->at) l->at = e->at;
            }
            l->head++;
            if (e->kind == CIR_REC_HALT) break;
        }
        if (l->head == l->queue.n) l->head = l->queue.n = l->behind = 0;
        if (l->halted) {
            /* (at least one step with what the program did last) */
            if (!l->moved && l->extra < half) return ran;
            if (l->moved) cir_linkStep(p, 0);
            else { cir_linkStep(p, 0); l->extra -= p->dt; }
            ran++;
            counts = 0;
        } else {
            if (l->at + half > until || (!l->on && !l->moved)) return ran;
            {
                /* (at rest: all but the last steps up to the next record at once) */
                const double next = l->head < l->queue.n ? cir_min(until, l->queue.d[l->head].at) : until;
                const int64_t n = cir_linkResting(p) ? (int64_t)((next - l->at) / p->dt) - 1 : 0;
                if (n > 1) { cir_restSteps(p, n); l->at += (double)n * p->dt; ran += n; continue; }
            }
            cir_linkStep(p, counts);
            ran++;
        }
        if (budget > 0 && (ran & 31) == 0 && cir_wallSeconds() - begun > budget) { *more = 1; return ran; }
    }
    return ran;
}
/* Behind by more than a quarter of a second - the computer cannot keep up, or the simulation was paused: it goes on from there; the records in between are put to it at once. The seconds
 * left out. */
static double cir_linkSkip(struct CirLink* l, double until) {
    double halt = until, left;
    size_t k;
    if (l->halted || until - l->at <= 0.25) return 0;
    for (k = l->head; k < l->queue.n; k++) if (l->queue.d[k].kind == CIR_REC_HALT) { halt = l->queue.d[k].at; break; }
    halt = cir_min(halt, until);
    if (halt - l->at <= 0.25) return 0;
    left = halt - l->at - 0.25;
    l->at = halt - 0.25;
    return left;
}
/* The runner of a plan with a link that has a program: what is due now. */
static int64_t cir_linkRun(CirPlan* p, double wall, double* lost, int* more) {
    struct CirLink* l = p->link;
    double until = cir_min(wall - l->lag, l->known) - l->offset;
    double passed = cir_max(0, cir_min(0.05, wall - l->lastWall));
    if (l->lastWall > 0 && l->halted && l->runOn) l->extra = cir_min(0.25, l->extra + passed);
    l->lastWall = wall;
    *lost += cir_linkSkip(l, until);
    return cir_linkAdvance(p, until, 0.001, more);
}

static uint32_t cir_rec32(const uint8_t* b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24; }
static double cir_recMicros(const uint8_t* b) { return (double)(int64_t)((uint64_t)cir_rec32(b) | (uint64_t)cir_rec32(b + 4) << 32) * 1e-6; }
static void cir_linkFeed(struct CirLink* l, const uint8_t* b, size_t count, double known) {
    size_t i, k;
    for (i = 0; i + CIR_REC <= count; i += CIR_REC, b += CIR_REC) {
        CirLinkEvent e;
        e.kind = b[0]; e.device = b[1]; e.line = b[2]; e.mode = b[3]; e.out = b[4] & 1; e.pull = b[5];
        e.at = cir_recMicros(b + 8);
        e.wall = 0; e.hz = e.duty = 0;
        memcpy(e.bytes, b + 16, sizeof e.bytes);
        e.value = e.kind == CIR_REC_BYTES ? cir_rec32(b + 16) : b[4];
        if (cir_linkChanges(e.kind)) {
            for (k = 0; k < l->pins.n; k++) if (l->pins.d[k].device == e.device && (e.kind == CIR_REC_BYTES || l->pins.d[k].line == e.line)) break;
            if (k == l->pins.n) continue;
            e.hz = cir_rec32(b + 16) * 1e-3; e.duty = cir_rec32(b + 20) * 1e-9;
        } else if (e.kind >= CIR_REC_TIME && e.kind <= CIR_REC_END) {
            e.wall = cir_recMicros(b + 16);
            if (e.kind == CIR_REC_TIME && !l->on) {
                /* a program begins */
                l->queue.n = l->head = 0;
                for (k = 0; k < l->pins.n; k++) cir_linkBegin(&l->pins.d[k]);
                l->on = 1; l->halted = 0; l->extra = 0; l->at = e.at; l->offset = e.wall - e.at; l->moved = 1; l->lastWall = 0;
                l->taken = l->late = 0; l->latest = 0; l->out.n = 0;
                continue;
            }
        } else continue;
        CIR_PUSH(l->queue, e);
    }
    if (known > l->known) l->known = known;
}

/* ---- natives ---- */
static CIR_VEC(struct CirLink*) g_cirLinks;
static struct CirLink* cir_link(Value h) { return h.i > 0 && (size_t)h.i < g_cirLinks.n ? g_cirLinks.d[h.i] : NULL; }
static void cir_linksReset(void) {
    size_t i;
    for (i = 1; i < g_cirLinks.n; i++) { cir_linkFree(g_cirLinks.d[i]); g_cirLinks.d[i] = NULL; }
}
/* A link (lag: seconds the circuit runs behind the program). */
static Value cir_LinkNew(Value lag) {
    struct CirLink* l = (struct CirLink*)calloc(1, sizeof *l);
    if (!l) return Int(-1);
    l->lag = cir_D(lag);
    if (g_cirLinks.n == 0) CIR_PUSH(g_cirLinks, NULL);
    CIR_PUSH(g_cirLinks, l);
    return Int((int64_t)g_cirLinks.n - 1);
}
static Value fire_cir_LinkNew(Value lag) { CIR_LOCKED(cir_LinkNew(lag)); }
static Value cir_LinkFree(Value h) {
    struct CirLink* l = cir_link(h);
    size_t i;
    if (!l) return Undef();
    for (i = 1; i < g_cirPlans.n; i++) if (g_cirPlans.d[i] && g_cirPlans.d[i]->link == l) g_cirPlans.d[i]->link = NULL;
    g_cirLinks.d[h.i] = NULL;
    cir_linkFree(l);
    return Undef();
}
static Value fire_cir_LinkFree(Value h) { CIR_LOCKED(cir_LinkFree(h)); }
/* A place for a pin: one that was given back, or a new one. */
static int64_t cir_linkPlace(struct CirLink* l, const CirLinkPin* q) {
    size_t k;
    l->moved = 1;
    for (k = 0; k < l->pins.n; k++) if (l->pins.d[k].device < 0) { l->pins.d[k] = *q; if (l->on) cir_linkBegin(&l->pins.d[k]); return (int64_t)k; }
    CIR_PUSH(l->pins, *q);
    if (l->on) cir_linkBegin(&l->pins.d[l->pins.n - 1]);
    return (int64_t)l->pins.n - 1;
}
/* The part of the pin is gone. */
static Value cir_LinkDrop(Value h, Value index) {
    struct CirLink* l = cir_link(h);
    CirLinkPin* q;
    if (!l || index.i < 0 || (size_t)index.i >= l->pins.n) return Undef();
    q = &l->pins.d[index.i];
    memset(q, 0, sizeof *q);
    cir_linkUnset(q);
    q->device = q->nl = -1;
    return Undef();
}
static Value fire_cir_LinkDrop(Value h, Value index) { CIR_LOCKED(cir_LinkDrop(h, index)); }
/* A pin (index -1: a new one, its index) or its numbers anew: the line, volts of the supply, ohms of its output and of its pull resistors, siemens of the resistors of the board. */
static Value cir_LinkPin(Value h, Value index, Value device, Value line, Value supply, Value rout, Value pull, Value fixedUp, Value fixedDown) {
    struct CirLink* l = cir_link(h);
    CirLinkPin* q;
    if (!l || index.i >= (int64_t)l->pins.n || !(cir_D(rout) > 0) || !(cir_D(pull) > 0)) return Int(-1);
    if (index.i < 0) {
        CirLinkPin fresh;
        memset(&fresh, 0, sizeof fresh);
        cir_linkUnset(&fresh);
        fresh.nl = -1;
        index = Int(cir_linkPlace(l, &fresh));
    }
    q = &l->pins.d[index.i];
    q->device = (int)device.i; q->line = (int)line.i;
    q->supply = cir_D(supply); q->rout = cir_D(rout); q->pull = cir_D(pull);
    q->fixedUp = cir_D(fixedUp); q->fixedDown = cir_D(fixedDown);
    q->told = -1;
    l->moved = 1;
    return index;
}
static Value fire_cir_LinkPin(Value h, Value index, Value device, Value line, Value supply, Value rout, Value pull, Value fixedUp, Value fixedDown) {
    CIR_LOCKED(cir_LinkPin(h, index, device, line, supply, rout, pull, fixedUp, fixedDown));
}
/* A channel of a converter on the simulated I2C bus of the program (Circuits.I2cAdc, Circuits.I2cDac): its address, the channel, the voltage of the largest number, the bits of its
 * numbers; `rout`: an output with that many ohms (0: an input). */
static Value cir_LinkConverter(Value h, Value address, Value channel, Value reference, Value bits, Value rout) {
    struct CirLink* l = cir_link(h);
    CirLinkPin q;
    if (!l || address.i < 0 || address.i > 127 || channel.i < 0 || channel.i > 127 || !(cir_D(reference) > 0) || bits.i < 1 || bits.i > 16 || !(cir_D(rout) >= 0)) return Int(-1);
    memset(&q, 0, sizeof q);
    cir_linkUnset(&q);
    q.kind = cir_D(rout) > 0 ? CIR_AT_DAC : CIR_AT_ADC;
    q.nl = -1; q.device = CIR_ON_I2C; q.line = (int)address.i; q.channel = (int)channel.i; q.bits = (int)bits.i;
    q.supply = cir_D(reference); q.pull = 1e9;
    q.rout = cir_D(rout) > 0 ? cir_D(rout) : 1e9;
    return Int(cir_linkPlace(l, &q));
}
static Value fire_cir_LinkConverter(Value h, Value address, Value channel, Value reference, Value bits, Value rout) {
    CIR_LOCKED(cir_LinkConverter(h, address, channel, reference, bits, rout));
}
/* A pin of the shift registers at the simulated SPI device of the program: a bit of the bytes sent (0 to 7 the last one, 8 to 15 the one before, ...) as an output with `rout` ohms, or
 * (0) a bit of the answer, an input: 0 to 7 the first byte of every transfer. */
static Value cir_LinkBit(Value h, Value bit, Value supply, Value rout) {
    struct CirLink* l = cir_link(h);
    CirLinkPin q;
    if (!l || bit.i < 0 || bit.i > 31 || !(cir_D(supply) > 0) || !(cir_D(rout) >= 0)) return Int(-1);
    memset(&q, 0, sizeof q);
    cir_linkUnset(&q);
    q.kind = cir_D(rout) > 0 ? CIR_AT_SENT : CIR_AT_ANSWER;
    q.nl = -1; q.device = CIR_ON_SPI; q.line = (int)bit.i;
    q.supply = cir_D(supply); q.pull = 1e9;
    q.rout = cir_D(rout) > 0 ? cir_D(rout) : 1e9;
    return Int(cir_linkPlace(l, &q));
}
/* A display at a simulated bus of the program: the device of the records (CIR_ON_I2C, CIR_ON_SPI) and its address there (SPI: 0). */
static Value cir_LinkChip(Value h, Value device, Value address) {
    struct CirLink* l = cir_link(h);
    CirLinkPin q;
    if (!l || address.i < 0 || address.i > 127 || (device.i != CIR_ON_I2C && device.i != CIR_ON_SPI)) return Int(-1);
    memset(&q, 0, sizeof q);
    cir_linkUnset(&q);
    q.kind = CIR_AT_CHIP;
    q.nl = q.chip = -1; q.device = (int)device.i; q.line = (int)address.i;
    q.supply = q.pull = q.rout = 1;
    return Int(cir_linkPlace(l, &q));
}
static Value fire_cir_LinkChip(Value h, Value device, Value address) { CIR_LOCKED(cir_LinkChip(h, device, address)); }
static Value fire_cir_LinkBit(Value h, Value bit, Value supply, Value rout) { CIR_LOCKED(cir_LinkBit(h, bit, supply, rout)); }
/* The records for the program since the last question: how many bytes of `buffer` they fill (what finds no room waits). */
static Value cir_LinkFetch(Value h, Buf* target) {
    struct CirLink* l = cir_link(h);
    size_t n;
    if (!l) return Int(-1);
    n = target->length / CIR_REC * CIR_REC;
    if (n > l->out.n) n = l->out.n;
    if (n > 0) {
        memcpy(target->data, l->out.d, n);
        memmove(l->out.d, l->out.d + n, l->out.n - n);
        l->out.n -= n;
    }
    return Int((int64_t)n);
}
static Value fire_cir_LinkFetch(Value h, Value buffer) {
    Buf* target = bufferArg(buffer, "Circuits.PinLink.Fetch");
    if (target == NULL) return Undef();
    CIR_LOCKED(cir_LinkFetch(h, target));
}
/* What the circuit does with the pin: bit 0 the level, bit 1 nothing outside of the chip holds it, bit 2 it works against the output; -1: not known (no program, no step yet). */
static Value cir_LinkSensed(Value h, Value pin) {
    struct CirLink* l = cir_link(h);
    if (!l || pin.i < 0 || (size_t)pin.i >= l->pins.n || l->pins.d[pin.i].told < 0) return Int(-1);
    if (l->pins.d[pin.i].told == CIR_IN_NONE && l->pins.d[pin.i].kind == CIR_AT_SENT) return Int(l->pins.d[pin.i].out);   /* (an output nothing works against has its own level) */
    return Int(l->pins.d[pin.i].told & 127);
}
/* The number an output of a converter gives now (-1: it is none). */
static Value cir_LinkNumber(Value h, Value pin) {
    struct CirLink* l = cir_link(h);
    if (!l || pin.i < 0 || (size_t)pin.i >= l->pins.n || l->pins.d[pin.i].kind != CIR_AT_DAC) return Int(-1);
    return Int(l->pins.d[pin.i].number);
}
static Value fire_cir_LinkNumber(Value h, Value pin) { CIR_LOCKED(cir_LinkNumber(h, pin)); }
static Value fire_cir_LinkSensed(Value h, Value pin) { CIR_LOCKED(cir_LinkSensed(h, pin)); }
/* The pin is at the node of the plan (which from now on runs on the time of the link). */
static Value cir_LinkBind(Value plan, Value h, Value pin, Value node) {
    CirPlan* p = cir_plan(plan);
    struct CirLink* l = cir_link(h);
    CirNonlinear e;
    if (!p || !l || pin.i < 0 || (size_t)pin.i >= l->pins.n) return Int(-1);
    cir_nlInit(&e);
    e.kind = CIR_NL_LINE;
    e.terminals = 2;
    e.node[0] = (int)node.i; e.node[1] = -1;
    e.st[0] = 1e-9;
    cir_mark(p, e.node[0], e.node[0]);
    cir_join(p, e.node[0], -1);
    CIR_PUSH(p->nonlinear, e);
    if (p->link != l) {
        /* (the first pin of a new plan: the others are not in it yet) */
        size_t k;
        for (k = 0; k < l->pins.n; k++) l->pins.d[k].nl = l->pins.d[k].chip = -1;
        p->link = l;
    }
    l->pins.d[pin.i].nl = (int)p->nonlinear.n - 1;
    cir_linkPut(p, &l->pins.d[pin.i], l->at);
    return Int(l->pins.d[pin.i].nl);
}
/* ... of a display: its chip in the plan. */
static Value cir_LinkBindChip(Value plan, Value h, Value pin, Value chip) {
    CirPlan* p = cir_plan(plan);
    struct CirLink* l = cir_link(h);
    size_t k;
    if (!p || !l || pin.i < 0 || (size_t)pin.i >= l->pins.n || l->pins.d[pin.i].kind != CIR_AT_CHIP || chip.i < 0 || (size_t)chip.i >= p->chips.n) return Bool(false);
    if (p->link != l) {
        for (k = 0; k < l->pins.n; k++) l->pins.d[k].nl = l->pins.d[k].chip = -1;
        p->link = l;
    }
    l->pins.d[pin.i].chip = (int)chip.i;
    return Bool(true);
}
static Value fire_cir_LinkBindChip(Value plan, Value h, Value pin, Value chip) { CIR_LOCKED(cir_LinkBindChip(plan, h, pin, chip)); }
static Value fire_cir_LinkBind(Value plan, Value h, Value pin, Value node) { CIR_LOCKED(cir_LinkBind(plan, h, pin, node)); }
/* Records of the program: `count` bytes of `data` from `offset` on; every record up to `known` (seconds of the clock of the machine) is here now. The records still to come. */
static Value cir_LinkFeed(Value h, FireBytes data, Value offset, Value count, Value known) {
    struct CirLink* l = cir_link(h);
    if (!l) return Int(-1);
    if (offset.i >= 0 && count.i > 0 && (uint64_t)offset.i + (uint64_t)count.i <= data.length) cir_linkFeed(l, data.data + offset.i, (size_t)count.i, cir_D(known));
    else cir_linkFeed(l, NULL, 0, cir_D(known));
    return Int((int64_t)(l->queue.n - l->head));
}
static Value fire_cir_LinkFeed(Value h, Value data, Value offset, Value count, Value known) {
    FireBytes b;
    b.data = NULL; b.length = 0;
    if (data.kind != K_Undefined && !bytesArg(data, "Circuits.PinLink.Feed", &b)) return Undef();
    CIR_LOCKED(cir_LinkFeed(h, b, offset, count, known));
}
/* what 0: 1 the circuit runs on while the program stands; 1: simulate that many seconds although it stands (a switch was moved); 2: the program is gone (the pins stay); 3: the pins are
 * open again; 4: as a new one. */
static Value cir_LinkSet(Value h, Value what, Value value) {
    struct CirLink* l = cir_link(h);
    size_t k;
    if (!l) return Bool(false);
    if (what.i == 0) l->runOn = cir_D(value) != 0;
    else if (what.i == 1) { if (l->halted) l->extra = cir_max(l->extra, cir_D(value)); }
    else if (what.i == 2) { l->on = l->halted = 0; l->queue.n = l->head = 0; }
    else {
        for (k = 0; k < l->pins.n; k++) { cir_linkUnset(&l->pins.d[k]); l->moved = 1; }
        if (what.i == 4) { l->on = l->halted = 0; l->queue.n = l->head = l->out.n = 0; l->known = l->at = l->extra = l->offset = l->lastWall = 0; }
    }
    return Bool(true);
}
static Value fire_cir_LinkSet(Value h, Value what, Value value) { CIR_LOCKED(cir_LinkSet(h, what, value)); }
/* what 0: a program is there, 1: the circuit stands with it, 2: the time of the program it has reached, 3: records put to it, 4: those that came too late, 5: the most of that in seconds,
 * 6: records still to come. */
static Value cir_LinkInfo(Value h, Value what) {
    struct CirLink* l = cir_link(h);
    if (!l) return Float(0);
    switch ((int)what.i) {
        case 0: return Float(l->on);
        case 1: return Float(l->on && l->halted);
        case 2: return Float((Real)l->at);
        case 3: return Float((Real)l->taken);
        case 4: return Float((Real)l->late);
        case 5: return Float((Real)l->latest);
        default: return Float((Real)(l->queue.n - l->head));
    }
}
static Value fire_cir_LinkInfo(Value h, Value what) { CIR_LOCKED(cir_LinkInfo(h, what)); }
/* The plan up to the time `until` of the program, without the thread (tests, platforms without threads); the steps it took. */
static Value cir_LinkAdvance(Value h, Value until) {
    CirPlan* p = cir_plan(h);
    int more;
    if (!p || !p->compiled || !p->link || p->runner) return Int(-1);
    return Int(cir_linkAdvance(p, cir_D(until), 0, &more));
}
static Value fire_cir_LinkAdvance(Value h, Value until) { CIR_LOCKED(cir_LinkAdvance(h, until)); }
/* The program waits (lockstep): the plan up to the time `until` of the program now, at most `budget` seconds of the clock, also while its thread runs; what a converter holds back is
 * said. 1: it is there. */
static Value cir_LinkReach(Value h, Value until, Value budget) {
    CirPlan* p = cir_plan(h);
    struct CirLink* l;
    double to;
    size_t k;
    int more;
    if (!p || !p->compiled || !p->link || !p->link->on) return Int(0);
    l = p->link;
    /* (the step that has what the program did last, and the one in which a chip answers) */
    to = cir_D(until) + 2 * p->dt;
    cir_linkSkip(l, to);
    cir_linkAdvance(p, to, cir_D(budget), &more);
    if (more) return Int(0);
    for (k = 0; k < l->pins.n; k++) if (l->pins.d[k].kind == CIR_AT_ADC && l->pins.d[k].told >= 0) l->pins.d[k].looked = l->at - 1;
    if (!l->halted) cir_linkSense(p);
    return Int(1);
}
static Value fire_cir_LinkReach(Value h, Value until, Value budget) { CIR_LOCKED(cir_LinkReach(h, until, budget)); }
/* The clock of the machine in seconds, as the records have it. */
static Value fire_cir_LinkClock(void) { return Float((Real)cir_wallSeconds()); }
