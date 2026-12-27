/* The link of a program that is debugged to the simulation in the editor (docs/spec/SIM_OUTPUT.md, "Die Zeit"): what the program does with the lines of its simulated
 * GPIO chip goes to spark as records of a fixed size (native/abi/fire_pkg_abi.h, FIRE_SIM_RECORD), each with the time of the program - how long it has run, without the time it stood in the
 * debugger. The library of the package gpio puts them on their way (fire_host.sim_send); a thread of its own sends them, the program never waits.
 *
 * The other way come the levels the circuits put on the inputs of the program and the numbers of its converters: a second thread receives them, the libraries of gpio and i2c take
 * them when the program looks at a pin or at the bus (fire_host.sim_take).
 *
 * It is a second connection to the device host (vm_devhost.c: FIRE_DEVICE_HOST, the hello with a = 2); after the hello the records go without answers. Only a run under the debugger
 * of spark has FIRE_SIM_LINK=1; without it there is no link, no thread and no cost.
 *
 * A program that changes lines faster than the records can go (VM_SIM_BATCH every millisecond, about 25000 a second) loses changes, never the last one: when the queue is full, only the
 * newest state of each line is kept and sent - with the mark "changes before it were left out" - as soon as there is room. */

enum { VM_SIM_INBOX = 256, VM_SIM_DEVICES = 2 };   /* records that wait for the program, for each device */
enum { VM_SIM_QUEUE = 256, VM_SIM_ROOM = 48, VM_SIM_BATCH = 32, VM_SIM_LINES = 32 };   /* (ROOM: for the last states and the marks of the time when the queue is full) */

static dbg_socket g_vmSimSock = DBG_NO_SOCKET;
static dbg_mutex g_vmSimLock;
static dbg_cond g_vmSimCv;             /* something is in the queue; the sender is done */
static int g_vmSimOn;                  /* 1: linked (read without the lock by who only asks) */
static int g_vmSimQuit, g_vmSimDone;
static unsigned char g_vmSimQueue[VM_SIM_QUEUE + VM_SIM_ROOM][FIRE_SIM_RECORD];
static int g_vmSimHead, g_vmSimCount;
static unsigned char g_vmSimLast[VM_SIM_LINES][FIRE_SIM_RECORD];   /* the newest state of a line that did not find room */
static uint32_t g_vmSimHeld;           /* the lines that have one */
static int g_vmSimStanding;            /* threads that stand in the debugger */
static int64_t g_vmSimStart, g_vmSimStood, g_vmSimSince;   /* microseconds: the clock at time 0, how long it stood so far, since when it stands */

static unsigned char g_vmSimIn[VM_SIM_DEVICES][VM_SIM_INBOX][FIRE_SIM_RECORD];
static int g_vmSimInHead[VM_SIM_DEVICES];
static volatile int g_vmSimInCount[VM_SIM_DEVICES];   /* (read without the lock by who only asks) */

/* The clock of the machine in microseconds: monotonic, the same in every process (the circuits in spark read the same one). */
static int64_t vmSimClock(void) {
#if defined(_WIN32)
    LARGE_INTEGER count, frequency;
    QueryPerformanceCounter(&count);
    QueryPerformanceFrequency(&frequency);
    return (int64_t)(count.QuadPart / frequency.QuadPart) * 1000000 + (int64_t)(count.QuadPart % frequency.QuadPart) * 1000000 / frequency.QuadPart;
#else
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
#endif
}
static int64_t vmSimTime(int64_t now) { return (g_vmSimStanding > 0 ? g_vmSimSince : now) - g_vmSimStart - g_vmSimStood; }
static void vmSimPut64(unsigned char* p, int64_t v) { vmDevPut32(p, (uint32_t)v); vmDevPut32(p + 4, (uint32_t)((uint64_t)v >> 32)); }

/* (with the lock) a record at the end of the queue; false: it is full up to `limit` */
static bool vmSimPush(const unsigned char* record, int limit) {
    if (g_vmSimCount >= limit) return false;
    memcpy(g_vmSimQueue[(g_vmSimHead + g_vmSimCount) % (VM_SIM_QUEUE + VM_SIM_ROOM)], record, FIRE_SIM_RECORD);
    g_vmSimCount++;
    return true;
}
/* (with the lock) the states that did not find room, as far as there is some now */
static void vmSimPushHeld(int limit) {
    int i;
    for (i = 0; i < VM_SIM_LINES && g_vmSimHeld; i++) {
        if (!(g_vmSimHeld >> i & 1)) continue;
        if (!vmSimPush(g_vmSimLast[i], limit)) return;
        g_vmSimHeld &= ~((uint32_t)1 << i);
    }
}
/* (with the lock) a mark of the time: HALT, GO, TIME, END */
static void vmSimMark(int kind, int64_t now) {
    unsigned char r[FIRE_SIM_RECORD];
    memset(r, 0, sizeof r);
    r[0] = (unsigned char)kind;
    vmSimPut64(r + 8, vmSimTime(now));
    vmSimPut64(r + 16, now);
    vmSimPushHeld(VM_SIM_QUEUE + VM_SIM_ROOM);
    if (!vmSimPush(r, VM_SIM_QUEUE + VM_SIM_ROOM)) g_vmSimOn = 0;   /* (nobody reads any more) */
    dbgBroadcast(&g_vmSimCv);
}

static int32_t vmSimSend(const uint8_t* record, int32_t count) {
    unsigned char r[FIRE_SIM_RECORD];
    int line;
    if (!g_vmSimOn) return 0;
    if (count != FIRE_SIM_RECORD) return count == 0;
    memcpy(r, record, sizeof r);
    line = r[2] % VM_SIM_LINES;
    dbgLock(&g_vmSimLock);
    vmSimPut64(r + 8, vmSimTime(vmSimClock()));
    if ((g_vmSimHeld >> line & 1) || !vmSimPush(r, VM_SIM_QUEUE)) {
        r[6] |= 1;
        memcpy(g_vmSimLast[line], r, sizeof r);
        g_vmSimHeld |= (uint32_t)1 << line;
    } else if (g_vmSimCount == 1) dbgBroadcast(&g_vmSimCv);
    dbgUnlock(&g_vmSimLock);
    return 1;
}

/* A thread of the program stands in the debugger (1) or goes on (-1); the time of the program stands as long as one of them does. (dbgPark calls it, with the lock of the agent.) */
static void vmSimStand(int delta) {
    int64_t now;
    dbgLock(&g_vmSimLock);
    now = vmSimClock();
    if (delta > 0 && g_vmSimStanding == 0) { g_vmSimSince = now; g_vmSimStanding = 1; if (g_vmSimOn) vmSimMark(FIRE_SIM_HALT, now); }
    else if (delta > 0) g_vmSimStanding++;
    else if (g_vmSimStanding > 0 && --g_vmSimStanding == 0) { g_vmSimStood += now - g_vmSimSince; if (g_vmSimOn) vmSimMark(FIRE_SIM_GO, now); }
    dbgUnlock(&g_vmSimLock);
}

static int64_t vmSimNow(void) {
    int64_t t;
    dbgLock(&g_vmSimLock);
    t = vmSimTime(vmSimClock());
    dbgUnlock(&g_vmSimLock);
    return t;
}
static int32_t vmSimTake(int32_t device, uint8_t* record, int32_t size) {
    int took = 0;
    if (device < 0 || device >= VM_SIM_DEVICES || size < FIRE_SIM_RECORD || g_vmSimInCount[device] == 0) return 0;
    dbgLock(&g_vmSimLock);
    if (g_vmSimInCount[device] > 0) {
        memcpy(record, g_vmSimIn[device][g_vmSimInHead[device]], FIRE_SIM_RECORD);
        g_vmSimInHead[device] = (g_vmSimInHead[device] + 1) % VM_SIM_INBOX;
        g_vmSimInCount[device]--;
        took = 1;
    }
    dbgUnlock(&g_vmSimLock);
    return took;
}
/* (with the lock) A record of the simulation. The program does not look: when there is no room, it takes the place of the last one of the same line - the newest state is never lost. */
static void vmSimReceived(const unsigned char* r) {
    const int d = r[1];
    int i, at;
    if (d >= VM_SIM_DEVICES || (r[0] != FIRE_SIM_INPUT && r[0] != FIRE_SIM_VALUE)) return;
    at = (g_vmSimInHead[d] + g_vmSimInCount[d]) % VM_SIM_INBOX;
    if (g_vmSimInCount[d] < VM_SIM_INBOX) g_vmSimInCount[d]++;
    else {
        for (i = VM_SIM_INBOX - 1; i >= 0; i--) {
            at = (g_vmSimInHead[d] + i) % VM_SIM_INBOX;
            if (memcmp(g_vmSimIn[d][at], r, 4) == 0) break;
        }
        if (i < 0) { at = g_vmSimInHead[d]; g_vmSimInHead[d] = (at + 1) % VM_SIM_INBOX; }   /* (none of the same line: the oldest goes) */
    }
    memcpy(g_vmSimIn[d][at], r, FIRE_SIM_RECORD);
}
static void vmSimReceiver(void) {
    unsigned char in[32 * FIRE_SIM_RECORD];
    size_t have = 0;
    for (;;) {
        int k = dbgSockRecv(g_vmSimSock, (char*)in + have, sizeof in - have);
        size_t at;
        if (k <= 0) return;
        have += (size_t)k;
        dbgLock(&g_vmSimLock);
        for (at = 0; at + FIRE_SIM_RECORD <= have; at += FIRE_SIM_RECORD) vmSimReceived(in + at);
        dbgUnlock(&g_vmSimLock);
        have -= at;
        memmove(in, in + at, have);
    }
}

static void vmSimSender(void) {
    unsigned char out[VM_SIM_BATCH * FIRE_SIM_RECORD];
    dbgLock(&g_vmSimLock);
    for (;;) {
        int n = 0;
        size_t off = 0, size;
        while (g_vmSimCount == 0 && !g_vmSimQuit) dbgWait(&g_vmSimCv, &g_vmSimLock);
        while (n < VM_SIM_BATCH && g_vmSimCount > 0) {
            memcpy(out + n * FIRE_SIM_RECORD, g_vmSimQueue[g_vmSimHead], FIRE_SIM_RECORD);
            g_vmSimHead = (g_vmSimHead + 1) % (VM_SIM_QUEUE + VM_SIM_ROOM);
            g_vmSimCount--;
            n++;
        }
        vmSimPushHeld(VM_SIM_QUEUE);
        if (n == 0) break;
        dbgUnlock(&g_vmSimLock);
        size = (size_t)n * FIRE_SIM_RECORD;
        while (off < size) {
            int k = dbgSockSend(g_vmSimSock, (const char*)out + off, size - off);
            if (k <= 0) break;
            off += (size_t)k;
        }
        dbgLock(&g_vmSimLock);
        if (off < size) { g_vmSimOn = 0; break; }   /* (spark is gone) */
        if (n == VM_SIM_BATCH && !g_vmSimQuit) {
            dbgUnlock(&g_vmSimLock);
            fire_plat_sleepMs(1);
            dbgLock(&g_vmSimLock);
        }
    }
    g_vmSimDone = 1;
    dbgBroadcast(&g_vmSimCv);
    dbgUnlock(&g_vmSimLock);
}

/* The program is at its end: what its pins do from here - they are given back - is no change the simulation shows; it keeps the last state. */
static void vmSimLinkEnd(void) {
    int tries;
    if (g_vmSimSock == DBG_NO_SOCKET) return;
    dbgLock(&g_vmSimLock);
    if (g_vmSimOn) vmSimMark(FIRE_SIM_END, vmSimClock());
    g_vmSimOn = 0;
    g_vmSimQuit = 1;
    dbgBroadcast(&g_vmSimCv);
    for (tries = 0; !g_vmSimDone && tries < 20; tries++) dbgWaitMs(&g_vmSimCv, &g_vmSimLock, 50);
    dbgUnlock(&g_vmSimLock);
    g_dbgOnStand = NULL;
    dbgCloseSocket(g_vmSimSock);
    g_vmSimSock = DBG_NO_SOCKET;
}

/* (vmDevHostInstall, once the devices of the host are there) */
static void vmSimLinkInstall(fire_host* host) {
    const char* wanted = getenv("FIRE_SIM_LINK");
    char token[128];
    int64_t now;
    int i;
    if (wanted == NULL || strcmp(wanted, "1") != 0) return;
    g_vmSimSock = vmDevDial(token, sizeof token);
    if (g_vmSimSock == DBG_NO_SOCKET) return;
    if (!vmDevHello(g_vmSimSock, 2, token)) { dbgCloseSocket(g_vmSimSock); g_vmSimSock = DBG_NO_SOCKET; return; }
    dbgMutexInit(&g_vmSimLock);
    dbgCondInit(&g_vmSimCv);
    g_vmSimQuit = g_vmSimDone = g_vmSimHead = g_vmSimCount = g_vmSimStanding = 0;
    memset(g_vmSimInHead, 0, sizeof g_vmSimInHead);
    for (i = 0; i < VM_SIM_DEVICES; i++) g_vmSimInCount[i] = 0;
    g_vmSimHeld = 0;
    g_vmSimStood = 0;
    g_vmSimStart = now = vmSimClock();
    g_vmSimOn = 1;
    vmSimMark(FIRE_SIM_TIME, now);
    if (!dbgSpawn(vmSimSender)) { g_vmSimOn = 0; dbgCloseSocket(g_vmSimSock); g_vmSimSock = DBG_NO_SOCKET; return; }
    g_dbgOnStand = vmSimStand;
    host->sim_send = vmSimSend;
    if (!dbgSpawn(vmSimReceiver)) return;   /* (then the inputs of the program do not hear the circuits) */
    host->sim_take = vmSimTake;
    host->sim_now = vmSimNow;
}
