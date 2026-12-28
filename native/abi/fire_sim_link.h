/* The link of a program that is debugged to the simulation in the editor (docs/spec/SIM_OUTPUT.md, "Die Zeit"): what the program does with the lines of its simulated
 * GPIO chip and what it sends on its simulated buses goes to spark as records of a fixed size (fire_pkg_abi.h, FIRE_SIM_RECORD), each with the time of the program - how long it has run, without the time it stood in the
 * debugger. The bridges of the packages gpio, i2c and spi put them on their way (sim_send); a thread of its own sends them, the program never waits.
 *
 * The other way come the levels the circuits put on the inputs of the program and the numbers of its converters: a second thread receives them, the bridges take
 * them when the program looks at a pin or at a bus (sim_take).
 *
 * In lockstep (dbgSimReach; the simulation switches it on, FIRE_SIM_STEP) a program that reads a linked input waits for the circuits. It is off at the beginning; then nothing waits.
 *
 * It is part of the debug agent (native/runtime/fire_debug.h includes it), the same code for a program in the VM and a native one: the VM gives its libraries the functions in
 * fire_host, in a native debug build the bridges ask fire_simHost. It is a connection to the device host of spark (native/vm/vm_devhost.c has the protocol: FIRE_DEVICE_HOST, the
 * hello with a = 2); after the hello the records go without answers. Only a run under the debugger of spark has FIRE_SIM_LINK=1; without it there is no link and no thread, and a
 * build without the debugger has none of this.
 *
 * A program that changes lines faster than the records can go (SIM_BATCH every millisecond, about 25000 a second) loses changes, never the last one: when the queue is full, only the
 * newest state of each line and register is kept and sent - with the mark "changes before it were left out" - as soon as there is room. Of the bytes for a device without registers
 * (FIRE_SIM_WRITTEN) every one counts: there is no room for them (-1) instead, and the bridge waits a moment, as a real bus would have. */

/* Connects to FIRE_DEVICE_HOST=tcp:HOST:PORT;token=T; the token goes into `token`. No socket: the variable is not there, or nobody answers (told on stderr with `otherwise`). */
static dbg_socket dbgHostDial(char* token, size_t size, const char* otherwise) {
    const char* spec = getenv("FIRE_DEVICE_HOST");
    char addrText[64] = "127.0.0.1";
    const char *p, *colon, *semi, *tok;
    struct sockaddr_in addr;
    dbg_socket sock;
    int port, one = 1;
    token[0] = 0;
    if (spec == NULL || strncmp(spec, "tcp:", 4) != 0) return DBG_NO_SOCKET;
    p = spec + 4;
    semi = strchr(p, ';');
    colon = strchr(p, ':');
    if (!colon || (semi && colon > semi)) { fprintf(stderr, "fire: FIRE_DEVICE_HOST must be tcp:HOST:PORT;token=T\n"); return DBG_NO_SOCKET; }
    if ((size_t)(colon - p) < sizeof addrText) { memcpy(addrText, p, (size_t)(colon - p)); addrText[colon - p] = 0; }
    port = atoi(colon + 1);
    tok = semi ? strstr(semi, ";token=") : NULL;
    if (tok) {
        size_t n;
        tok += 7;
        n = strcspn(tok, ";");
        if (n >= size) n = size - 1;
        memcpy(token, tok, n);
        token[n] = 0;
    }
#if defined(_WIN32)
    { WSADATA wsa; if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) return DBG_NO_SOCKET; }
#endif
    sock = socket(AF_INET, SOCK_STREAM, 0);
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    if (sock == DBG_NO_SOCKET || inet_pton(AF_INET, addrText, &addr.sin_addr) != 1 || connect(sock, (struct sockaddr*)&addr, sizeof addr) != 0) {
        fprintf(stderr, "fire: cannot reach the devices of the host at %s:%d - %s\n", addrText, port, otherwise);
        if (sock != DBG_NO_SOCKET) dbgCloseSocket(sock);
        return DBG_NO_SOCKET;
    }
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof one);
    return sock;
}
enum { SIM_INBOX = 256, SIM_DEVICES = 3 };   /* records that wait for the program, for each device */
enum { SIM_HELD = 96, SIM_QUEUE = 256, SIM_ROOM = SIM_HELD + 16, SIM_BATCH = 32 };   /* (ROOM: for the last states and the marks of the time when the queue is full) */

static dbg_socket g_dbgSimSock = DBG_NO_SOCKET;
static dbg_mutex g_dbgSimLock;
static dbg_cond g_dbgSimCv;             /* something is in the queue; the sender is done */
static int g_dbgSimOn;                  /* 1: linked (read without the lock by who only asks) */
static int g_dbgSimQuit, g_dbgSimDone;
static unsigned char g_dbgSimQueue[SIM_QUEUE + SIM_ROOM][FIRE_SIM_RECORD];
static int g_dbgSimHead, g_dbgSimCount;
static unsigned char g_dbgSimLast[SIM_HELD][FIRE_SIM_RECORD];   /* the newest states of the lines and registers that did not find room, the first `g_dbgSimHeld` */
static int g_dbgSimHeld;
static volatile int g_dbgSimStep;       /* lockstep: who reads an input waits for the circuits (read without the lock by who only asks) */
static uint32_t g_dbgSimAsked, g_dbgSimReached;   /* the last question, and the last one that was answered */
static int g_dbgSimInTime;              /* ... and the circuits had come that far */
static uint32_t g_dbgSimMissed;         /* the question whose answer took too long (0: none): until it is there nobody waits */
static int g_dbgSimStanding;            /* threads that stand in the debugger */
static int64_t g_dbgSimStart, g_dbgSimStood, g_dbgSimSince;   /* microseconds: the clock at time 0, how long it stood so far, since when it stands */

static unsigned char g_dbgSimIn[SIM_DEVICES][SIM_INBOX][FIRE_SIM_RECORD];
static int g_dbgSimInHead[SIM_DEVICES];
static volatile int g_dbgSimInCount[SIM_DEVICES];   /* (read without the lock by who only asks) */

/* The clock of the machine in microseconds: monotonic, the same in every process (the circuits in spark read the same one). */
static int64_t dbgSimClock(void) {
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
static int64_t dbgSimTime(int64_t now) { return (g_dbgSimStanding > 0 ? g_dbgSimSince : now) - g_dbgSimStart - g_dbgSimStood; }
static void dbgSimPut32(unsigned char* p, uint32_t v) { p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24); }
static void dbgSimPut64(unsigned char* p, int64_t v) { dbgSimPut32(p, (uint32_t)v); dbgSimPut32(p + 4, (uint32_t)((uint64_t)v >> 32)); }

/* (with the lock) a record at the end of the queue; false: it is full up to `limit` */
static bool dbgSimPush(const unsigned char* record, int limit) {
    if (g_dbgSimCount >= limit) return false;
    memcpy(g_dbgSimQueue[(g_dbgSimHead + g_dbgSimCount) % (SIM_QUEUE + SIM_ROOM)], record, FIRE_SIM_RECORD);
    g_dbgSimCount++;
    return true;
}
/* (with the lock) the states that did not find room, as far as there is some now */
static void dbgSimPushHeld(int limit) {
    int n = 0;
    while (n < g_dbgSimHeld && dbgSimPush(g_dbgSimLast[n], limit)) n++;
    if (n == 0) return;
    g_dbgSimHeld -= n;
    memmove(g_dbgSimLast, g_dbgSimLast + n, (size_t)g_dbgSimHeld * FIRE_SIM_RECORD);
}
/* (with the lock) where the state of the line or register of the record is held (g_dbgSimHeld: nowhere yet) */
static int dbgSimHeldAt(const unsigned char* r) {
    int i;
    for (i = 0; i < g_dbgSimHeld; i++) if (memcmp(g_dbgSimLast[i], r, 3) == 0 && (r[0] != FIRE_SIM_REGISTER || g_dbgSimLast[i][3] == r[3])) break;
    return i;
}
/* (with the lock) a mark of the time: HALT, GO, TIME, END */
static void dbgSimMark(int kind, int64_t now) {
    unsigned char r[FIRE_SIM_RECORD];
    memset(r, 0, sizeof r);
    r[0] = (unsigned char)kind;
    dbgSimPut64(r + 8, dbgSimTime(now));
    dbgSimPut64(r + 16, now);
    dbgSimPushHeld(SIM_QUEUE + SIM_ROOM);
    if (!dbgSimPush(r, SIM_QUEUE + SIM_ROOM)) g_dbgSimOn = 0;   /* (nobody reads any more) */
    dbgBroadcast(&g_dbgSimCv);
}

static int32_t dbgSimSend(const uint8_t* record, int32_t count) {
    unsigned char r[FIRE_SIM_RECORD];
    int at;
    if (!g_dbgSimOn) return 0;
    if (count != FIRE_SIM_RECORD) return count == 0;
    memcpy(r, record, sizeof r);
    dbgLock(&g_dbgSimLock);
    dbgSimPut64(r + 8, dbgSimTime(dbgSimClock()));
    if (r[0] == FIRE_SIM_WRITTEN) {
        /* (behind the states that were held back, as the program did it) */
        at = g_dbgSimHeld == 0 && dbgSimPush(r, SIM_QUEUE) ? 1 : -1;
        if (at == 1 && g_dbgSimCount == 1) dbgBroadcast(&g_dbgSimCv);
        dbgUnlock(&g_dbgSimLock);
        return at;
    }
    at = dbgSimHeldAt(r);
    if (at < g_dbgSimHeld || !dbgSimPush(r, SIM_QUEUE)) {
        r[6] |= 1;
        if (at == SIM_HELD) { at--; memmove(g_dbgSimLast, g_dbgSimLast + 1, (size_t)at * FIRE_SIM_RECORD); }   /* (so many registers at once: the oldest of them is given up) */
        else if (at == g_dbgSimHeld) g_dbgSimHeld++;
        memcpy(g_dbgSimLast[at], r, sizeof r);
    } else if (g_dbgSimCount == 1) dbgBroadcast(&g_dbgSimCv);
    dbgUnlock(&g_dbgSimLock);
    return 1;
}

/* A thread of the program stands in the debugger (1) or goes on (-1); the time of the program stands as long as one of them does. (dbgPark, with the lock of the agent.) */
static void dbgSimStand(int delta) {
    int64_t now;
    if (g_dbgSimSock == DBG_NO_SOCKET) return;
    dbgLock(&g_dbgSimLock);
    now = dbgSimClock();
    if (delta > 0 && g_dbgSimStanding == 0) { g_dbgSimSince = now; g_dbgSimStanding = 1; if (g_dbgSimOn) dbgSimMark(FIRE_SIM_HALT, now); }
    else if (delta > 0) g_dbgSimStanding++;
    else if (g_dbgSimStanding > 0 && --g_dbgSimStanding == 0) { g_dbgSimStood += now - g_dbgSimSince; if (g_dbgSimOn) dbgSimMark(FIRE_SIM_GO, now); }
    if (delta > 0 && g_dbgSimStep) dbgBroadcast(&g_dbgSimCv);   /* (who waits for the circuits: they stand too) */
    dbgUnlock(&g_dbgSimLock);
}

static int64_t dbgSimNow(void) {
    int64_t t;
    dbgLock(&g_dbgSimLock);
    t = dbgSimTime(dbgSimClock());
    dbgUnlock(&g_dbgSimLock);
    return t;
}
static int32_t dbgSimTake(int32_t device, uint8_t* record, int32_t size) {
    int took = 0;
    if (device < 0 || device >= SIM_DEVICES || size < FIRE_SIM_RECORD || g_dbgSimInCount[device] == 0) return 0;
    dbgLock(&g_dbgSimLock);
    if (g_dbgSimInCount[device] > 0) {
        memcpy(record, g_dbgSimIn[device][g_dbgSimInHead[device]], FIRE_SIM_RECORD);
        g_dbgSimInHead[device] = (g_dbgSimInHead[device] + 1) % SIM_INBOX;
        g_dbgSimInCount[device]--;
        took = 1;
    }
    dbgUnlock(&g_dbgSimLock);
    return took;
}
/* A linked input is read: the circuits come to this moment first, if there is lockstep (fire_host.sim_reach). The program never hangs here: it waits at most SIM_PATIENCE milliseconds,
 * not at all while a thread stands in the debugger, and after an answer that took too long not again before that has come. */
enum { SIM_PATIENCE = 250 };
static int32_t dbgSimReach(void) {
    unsigned char r[FIRE_SIM_RECORD];
    int64_t end;
    uint32_t mine;
    int reached = 0;
    if (!g_dbgSimStep) return 0;
    dbgLock(&g_dbgSimLock);
    if (!g_dbgSimStep || !g_dbgSimOn || g_dbgSimStanding > 0 || (g_dbgSimMissed != 0 && (int32_t)(g_dbgSimReached - g_dbgSimMissed) < 0)) { dbgUnlock(&g_dbgSimLock); return 0; }
    end = dbgSimClock();
    memset(r, 0, sizeof r);
    r[0] = FIRE_SIM_ASK;
    r[4] = g_dbgSimMissed != 0;
    dbgSimPut64(r + 8, dbgSimTime(end));
    if (++g_dbgSimAsked == 0) g_dbgSimAsked = 1;
    mine = g_dbgSimAsked;
    dbgSimPut32(r + 16, mine);
    g_dbgSimMissed = 0;
    end += SIM_PATIENCE * 1000;
    dbgSimPushHeld(SIM_QUEUE + SIM_ROOM);   /* (behind everything the program did) */
    if (dbgSimPush(r, SIM_QUEUE + SIM_ROOM)) {
        dbgBroadcast(&g_dbgSimCv);
        for (;;) {
            int64_t left;
            if ((int32_t)(g_dbgSimReached - mine) >= 0) { reached = g_dbgSimInTime; break; }
            if (!g_dbgSimStep || !g_dbgSimOn || g_dbgSimStanding > 0) break;
            left = end - dbgSimClock();
            if (left <= 0) { g_dbgSimMissed = mine; break; }
            dbgWaitMs(&g_dbgSimCv, &g_dbgSimLock, (int)(left / 1000) + 1);
        }
    }
    dbgUnlock(&g_dbgSimLock);
    return reached;
}
/* (with the lock) A record of the simulation. The program does not look: when there is no room, it takes the place of the last one of the same line - the newest state is never lost. */
static void dbgSimReceived(const unsigned char* r) {
    const int d = r[1];
    int i, at;
    if (r[0] == FIRE_SIM_REACHED) {
        g_dbgSimReached = (uint32_t)r[16] | (uint32_t)r[17] << 8 | (uint32_t)r[18] << 16 | (uint32_t)r[19] << 24;
        g_dbgSimInTime = r[4];
        dbgBroadcast(&g_dbgSimCv);
        return;
    }
    if (r[0] == FIRE_SIM_STEP) {
        g_dbgSimStep = r[4] != 0;
        g_dbgSimMissed = 0;
        dbgBroadcast(&g_dbgSimCv);
        return;
    }
    if (d >= SIM_DEVICES || (r[0] != FIRE_SIM_INPUT && r[0] != FIRE_SIM_VALUE && r[0] != FIRE_SIM_THERE)) return;
    at = (g_dbgSimInHead[d] + g_dbgSimInCount[d]) % SIM_INBOX;
    if (g_dbgSimInCount[d] < SIM_INBOX) g_dbgSimInCount[d]++;
    else {
        for (i = SIM_INBOX - 1; i >= 0; i--) {
            at = (g_dbgSimInHead[d] + i) % SIM_INBOX;
            if (memcmp(g_dbgSimIn[d][at], r, 4) == 0) break;
        }
        if (i < 0) { at = g_dbgSimInHead[d]; g_dbgSimInHead[d] = (at + 1) % SIM_INBOX; }   /* (none of the same line: the oldest goes) */
    }
    memcpy(g_dbgSimIn[d][at], r, FIRE_SIM_RECORD);
}
static void dbgSimReceiver(void) {
    unsigned char in[32 * FIRE_SIM_RECORD];
    size_t have = 0;
    for (;;) {
        int k = dbgSockRecv(g_dbgSimSock, (char*)in + have, sizeof in - have);
        size_t at;
        if (k <= 0) break;
        have += (size_t)k;
        dbgLock(&g_dbgSimLock);
        for (at = 0; at + FIRE_SIM_RECORD <= have; at += FIRE_SIM_RECORD) dbgSimReceived(in + at);
        dbgUnlock(&g_dbgSimLock);
        have -= at;
        memmove(in, in + at, have);
    }
    /* (spark is gone: nobody answers) */
    dbgLock(&g_dbgSimLock);
    g_dbgSimStep = 0;
    dbgBroadcast(&g_dbgSimCv);
    dbgUnlock(&g_dbgSimLock);
}

static void dbgSimSender(void) {
    unsigned char out[SIM_BATCH * FIRE_SIM_RECORD];
    dbgLock(&g_dbgSimLock);
    for (;;) {
        int n = 0;
        size_t off = 0, size;
        while (g_dbgSimCount == 0 && !g_dbgSimQuit) dbgWait(&g_dbgSimCv, &g_dbgSimLock);
        while (n < SIM_BATCH && g_dbgSimCount > 0) {
            memcpy(out + n * FIRE_SIM_RECORD, g_dbgSimQueue[g_dbgSimHead], FIRE_SIM_RECORD);
            g_dbgSimHead = (g_dbgSimHead + 1) % (SIM_QUEUE + SIM_ROOM);
            g_dbgSimCount--;
            n++;
        }
        dbgSimPushHeld(SIM_QUEUE);
        if (n == 0) break;
        dbgUnlock(&g_dbgSimLock);
        size = (size_t)n * FIRE_SIM_RECORD;
        while (off < size) {
            int k = dbgSockSend(g_dbgSimSock, (const char*)out + off, size - off);
            if (k <= 0) break;
            off += (size_t)k;
        }
        dbgLock(&g_dbgSimLock);
        if (off < size) { g_dbgSimOn = 0; break; }   /* (spark is gone) */
        if (n == SIM_BATCH && !g_dbgSimQuit) {
            dbgUnlock(&g_dbgSimLock);
            fire_plat_sleepMs(1);
            dbgLock(&g_dbgSimLock);
        }
    }
    g_dbgSimDone = 1;
    dbgBroadcast(&g_dbgSimCv);
    dbgUnlock(&g_dbgSimLock);
}

/* The hello of the connection (the protocol of native/vm/vm_devhost.c); false: the host did not take it. */
static bool dbgSimHello(const char* token) {
    unsigned char b[9 + 128];
    size_t n = strlen(token), off, size = 9 + n;
    dbgSimPut32(b, (uint32_t)(5 + n));
    b[4] = 0;
    dbgSimPut32(b + 5, 2);
    memcpy(b + 9, token, n);
    for (off = 0; off < size;) {
        int k = dbgSockSend(g_dbgSimSock, (const char*)b + off, size - off);
        if (k <= 0) return false;
        off += (size_t)k;
    }
    for (off = 0; off < 8;) {   /* (u32 4, i32 1) */
        int k = dbgSockRecv(g_dbgSimSock, (char*)b + off, 8 - off);
        if (k <= 0) return false;
        off += (size_t)k;
    }
    return b[0] == 4 && b[4] == 1;
}

/* The program is at its end: what its pins do from here - they are given back - is no change the simulation shows; it keeps the last state. */
void fire_dbgEnding(void) {
    int tries;
    if (g_dbgSimSock == DBG_NO_SOCKET) return;
    dbgLock(&g_dbgSimLock);
    if (g_dbgSimOn) dbgSimMark(FIRE_SIM_END, dbgSimClock());
    g_dbgSimOn = 0;
    g_dbgSimQuit = 1;
    dbgBroadcast(&g_dbgSimCv);
    for (tries = 0; !g_dbgSimDone && tries < 20; tries++) dbgWaitMs(&g_dbgSimCv, &g_dbgSimLock, 50);
    dbgUnlock(&g_dbgSimLock);
    dbgCloseSocket(g_dbgSimSock);
    g_dbgSimSock = DBG_NO_SOCKET;
}

/* (a native program: fire_dbgStart, before the main thread stands at its entry; the VM: with its device host) */
static void dbgSimStart(void) {
    const char* wanted = getenv("FIRE_SIM_LINK");
    char token[128];
    int64_t now;
    int i;
    if (wanted == NULL || strcmp(wanted, "1") != 0) return;
    g_dbgSimSock = dbgHostDial(token, sizeof token, "the program is not connected to the simulation");
    if (g_dbgSimSock == DBG_NO_SOCKET) return;
    if (!dbgSimHello(token)) { dbgCloseSocket(g_dbgSimSock); g_dbgSimSock = DBG_NO_SOCKET; return; }
    dbgMutexInit(&g_dbgSimLock);
    dbgCondInit(&g_dbgSimCv);
    g_dbgSimQuit = g_dbgSimDone = g_dbgSimHead = g_dbgSimCount = g_dbgSimStanding = 0;
    memset(g_dbgSimInHead, 0, sizeof g_dbgSimInHead);
    for (i = 0; i < SIM_DEVICES; i++) g_dbgSimInCount[i] = 0;
    g_dbgSimHeld = 0;
    g_dbgSimStep = 0;
    g_dbgSimAsked = g_dbgSimReached = g_dbgSimMissed = 0;
    g_dbgSimStood = 0;
    g_dbgSimStart = now = dbgSimClock();
    g_dbgSimOn = 1;
    dbgSimMark(FIRE_SIM_TIME, now);
    if (!dbgSpawn(dbgSimSender)) { g_dbgSimOn = 0; dbgCloseSocket(g_dbgSimSock); g_dbgSimSock = DBG_NO_SOCKET; return; }
    (void)dbgSpawn(dbgSimReceiver);   /* (without it the inputs of the program do not hear the circuits) */
}

/* What the bridges of gpio, i2c and spi call (fire_host.sim_*). */
const fire_host* fire_simHost(void) {
    static fire_host host;
    if (host.size == 0) {
        host.sim_send = dbgSimSend;
        host.sim_take = dbgSimTake;
        host.sim_now = dbgSimNow;
        host.sim_reach = dbgSimReach;
        host.size = (int32_t)sizeof host;
    }
    return g_dbgSimOn ? &host : NULL;
}
