/* The pins of a program at a circuit (docs/spec/SIM_OUTPUT.md, "Die Zeit"): what the program under the debugger of the editor does with the lines of its simulated GPIO chip comes as records
 * with a time (native/abi/fire_pkg_abi.h: FIRE_SIM_RECORD), and the circuit follows - every change at its own moment of the simulated time.
 *
 * A link belongs to one circuit. It has the pins (which line, the supply, the resistors of the board), the records that are still to come and the clock: the circuit runs on the time of
 * the program - the clock of the machine without the time the program stood -, a little behind it (`lag`) and never past the moment up to which every record is here (`known`). It stands
 * where the program stands. A pin is a resistance and a source at its node (CIR_NL_LINE) whose numbers change with the program; the plan stays as it is.
 *
 * Included by fire_bridge_circuits.h, everything under the kernel lock. */

/* (the numbers of native/abi/fire_pkg_abi.h: a native program has them without that header) */
enum { CIR_REC = 24, CIR_REC_LINE = 1, CIR_REC_TIME = 2, CIR_REC_HALT = 3, CIR_REC_GO = 4, CIR_REC_END = 5 };
enum { CIR_PIN_UNSET = 0, CIR_PIN_INPUT = 1, CIR_PIN_OUTPUT = 2, CIR_PIN_DRAIN = 3, CIR_PIN_PWM = 4 };

typedef struct CirLinkPin {
    int device, line;
    double supply, rout, pull;      /* volts, ohms of the output, ohms of the pull resistors in the chip */
    double fixedUp, fixedDown;      /* siemens of the resistors of the board */
    int mode, out, pullKind;        /* as the program set it up (the last record that was put to the circuit) */
    double hz, duty, since;         /* PWM; when its first period began */
    int nl;                         /* its part in the plan (-1: none) */
} CirLinkPin;
typedef struct CirLinkEvent {
    double at;                      /* seconds of the time of the program */
    double wall;                    /* HALT, GO, TIME: the clock of the machine */
    int kind, device, line, mode, out, pull;
    double hz, duty;
} CirLinkEvent;
struct CirLink {
    CIR_VEC(CirLinkPin) pins;
    CIR_VEC(CirLinkEvent) queue;    /* in the order they came; from `head` on */
    size_t head;
    int on;                         /* a program is there (from the first TIME to END) */
    int halted;                     /* the circuit has reached the place where the program stands */
    int runOn;                      /* it runs on while the program stands */
    int moved;                      /* a pin changed and no step has seen it */
    double offset;                  /* clock of the machine - time of the program */
    double known;                   /* clock of the machine: every record up to here is in the queue */
    double lag;
    double at;                      /* the time of the program the circuit has reached */
    double extra;                   /* seconds to simulate although the program stands */
    double lastWall;
    int64_t taken, late;            /* records put to the circuit; those that came after their moment had passed */
    double latest;                  /* the most a record came too late (seconds) */
};

static void cir_linkFree(struct CirLink* l) { if (l) { CIR_FREE(l->pins); CIR_FREE(l->queue); free(l); } }
static void cir_linkUnset(CirLinkPin* q) { q->mode = CIR_PIN_UNSET; q->out = q->pullKind = 0; q->hz = q->duty = q->since = 0; }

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
static void cir_linkPut(CirPlan* p, const CirLinkPin* q, double a) {
    double g = 1e-9 + q->fixedUp + q->fixedDown, i = q->fixedUp * q->supply;   /* (1 GOhm: what an open input leaks) */
    CirNonlinear* e;
    if (q->nl < 0 || (size_t)q->nl >= p->nonlinear.n) return;
    if (q->mode == CIR_PIN_OUTPUT || q->mode == CIR_PIN_PWM || (q->mode == CIR_PIN_DRAIN && !q->out)) {
        double high = q->mode == CIR_PIN_PWM ? cir_linkShare(q, a, p->dt) : q->mode == CIR_PIN_OUTPUT && q->out ? 1 : 0;
        g += 1 / q->rout; i += high * q->supply / q->rout;
    } else if (q->mode != CIR_PIN_UNSET && q->pullKind != 0) {
        g += 1 / q->pull;
        if (q->pullKind == 1) i += q->supply / q->pull;
    }
    e = &p->nonlinear.d[q->nl];
    e->st[0] = g; e->st[1] = i;
}
static void cir_linkTake(struct CirLink* l, const CirLinkEvent* e) {
    size_t k;
    l->taken++;
    if (l->at - e->at > 1e-3) { l->late++; if (l->at - e->at > l->latest) l->latest = l->at - e->at; }
    for (k = 0; k < l->pins.n; k++) {
        CirLinkPin* q = &l->pins.d[k];
        if (q->device != e->device || q->line != e->line) continue;
        if (e->mode == CIR_PIN_PWM && (q->mode != CIR_PIN_PWM || q->hz != e->hz)) q->since = e->at;
        q->mode = e->mode; q->out = e->out; q->pullKind = e->pull; q->hz = e->hz; q->duty = e->duty;
        l->moved = 1;
    }
}
/* One step of the plan with the pins as they are at its start; `counts`: the time of the program goes with it. */
static void cir_linkStep(CirPlan* p, int counts) {
    struct CirLink* l = p->link;
    size_t k;
    double was = p->time;
    for (k = 0; k < l->pins.n; k++) cir_linkPut(p, &l->pins.d[k], l->at);
    cir_stepHeld(p);
    l->moved = 0;
    if (counts) l->at += p->time - was;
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
            if (l->halted ? e->kind == CIR_REC_LINE : e->at > l->at + half) break;
            if (e->kind == CIR_REC_LINE) cir_linkTake(l, e);
            else if (e->kind == CIR_REC_HALT) l->halted = 1;
            else if (e->kind == CIR_REC_END) { l->on = 0; l->halted = 0; l->extra = 0; }
            else {
                if (e->kind == CIR_REC_TIME) {
                    /* (another program, before the circuit had reached the end of the last one) */
                    for (k = 0; k < l->pins.n; k++) cir_linkUnset(&l->pins.d[k]);
                    l->on = 1; l->at = e->at; l->moved = 1; l->taken = l->late = 0; l->latest = 0;
                }
                l->halted = 0; l->extra = 0; l->offset = e->wall - e->at; if (e->at > l->at) l->at = e->at;
            }
            l->head++;
            if (e->kind == CIR_REC_HALT) break;
        }
        if (l->head == l->queue.n) l->head = l->queue.n = 0;
        if (l->halted) {
            /* (at least one step with what the program did last) */
            if (!l->moved && l->extra < half) return ran;
            if (l->moved) cir_linkStep(p, 0);
            else { cir_linkStep(p, 0); l->extra -= p->dt; }
            ran++;
            counts = 0;
        } else {
            if (l->at + half > until || (!l->on && !l->moved)) return ran;
            cir_linkStep(p, counts);
            ran++;
        }
        if (budget > 0 && (ran & 31) == 0 && cir_wallSeconds() - begun > budget) { *more = 1; return ran; }
    }
    return ran;
}
/* The runner of a plan with a link that has a program: what is due now. */
static int64_t cir_linkRun(CirPlan* p, double wall, double* lost, int* more) {
    struct CirLink* l = p->link;
    double until = cir_min(wall - l->lag, l->known) - l->offset;
    double passed = cir_max(0, cir_min(0.05, wall - l->lastWall));
    if (l->lastWall > 0 && l->halted && l->runOn) l->extra = cir_min(0.25, l->extra + passed);
    l->lastWall = wall;
    /* (behind by more than a quarter of a second - the computer cannot keep up: it goes on from here; the records in between are put to it at once) */
    if (!l->halted && until - l->at > 0.25) {
        double halt = until;
        size_t k;
        for (k = l->head; k < l->queue.n; k++) if (l->queue.d[k].kind == CIR_REC_HALT) { halt = l->queue.d[k].at; break; }
        halt = cir_min(halt, until);
        if (halt - l->at > 0.25) { *lost += halt - l->at - 0.25; l->at = halt - 0.25; }
    }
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
        if (e.kind == CIR_REC_LINE) {
            for (k = 0; k < l->pins.n; k++) if (l->pins.d[k].device == e.device && l->pins.d[k].line == e.line) break;
            if (k == l->pins.n) continue;
            e.hz = cir_rec32(b + 16) * 1e-3; e.duty = cir_rec32(b + 20) * 1e-9;
        } else if (e.kind >= CIR_REC_TIME && e.kind <= CIR_REC_END) {
            e.wall = cir_recMicros(b + 16);
            if (e.kind == CIR_REC_TIME && !l->on) {
                /* a program begins */
                l->queue.n = l->head = 0;
                for (k = 0; k < l->pins.n; k++) cir_linkUnset(&l->pins.d[k]);
                l->on = 1; l->halted = 0; l->extra = 0; l->at = e.at; l->offset = e.wall - e.at; l->moved = 1; l->lastWall = 0;
                l->taken = l->late = 0; l->latest = 0;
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
/* A pin (index -1: a new one, its index) or its numbers anew: the line, volts of the supply, ohms of its output and of its pull resistors, siemens of the resistors of the board. */
static Value cir_LinkPin(Value h, Value index, Value device, Value line, Value supply, Value rout, Value pull, Value fixedUp, Value fixedDown) {
    struct CirLink* l = cir_link(h);
    CirLinkPin* q;
    if (!l || index.i >= (int64_t)l->pins.n || !(cir_D(rout) > 0) || !(cir_D(pull) > 0)) return Int(-1);
    if (index.i < 0) {
        CirLinkPin fresh;
        memset(&fresh, 0, sizeof fresh);
        fresh.nl = -1;
        CIR_PUSH(l->pins, fresh);
        index = Int((int64_t)l->pins.n - 1);
    }
    q = &l->pins.d[index.i];
    q->device = (int)device.i; q->line = (int)line.i;
    q->supply = cir_D(supply); q->rout = cir_D(rout); q->pull = cir_D(pull);
    q->fixedUp = cir_D(fixedUp); q->fixedDown = cir_D(fixedDown);
    l->moved = 1;
    return index;
}
static Value fire_cir_LinkPin(Value h, Value index, Value device, Value line, Value supply, Value rout, Value pull, Value fixedUp, Value fixedDown) {
    CIR_LOCKED(cir_LinkPin(h, index, device, line, supply, rout, pull, fixedUp, fixedDown));
}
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
        for (k = 0; k < l->pins.n; k++) l->pins.d[k].nl = -1;
        p->link = l;
    }
    l->pins.d[pin.i].nl = (int)p->nonlinear.n - 1;
    cir_linkPut(p, &l->pins.d[pin.i], l->at);
    return Int(l->pins.d[pin.i].nl);
}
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
 * open again. */
static Value cir_LinkSet(Value h, Value what, Value value) {
    struct CirLink* l = cir_link(h);
    size_t k;
    if (!l) return Bool(false);
    if (what.i == 0) l->runOn = cir_D(value) != 0;
    else if (what.i == 1) { if (l->halted) l->extra = cir_max(l->extra, cir_D(value)); }
    else if (what.i == 2) { l->on = l->halted = 0; l->queue.n = l->head = 0; }
    else for (k = 0; k < l->pins.n; k++) { cir_linkUnset(&l->pins.d[k]); l->moved = 1; }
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
/* The clock of the machine in seconds, as the records have it. */
static Value fire_cir_LinkClock(void) { return Float((Real)cir_wallSeconds()); }
