/* SPDX-License-Identifier: MIT
   LIVE seed runs steps [mode [trace]]
     mode      0 as usual, 1 a clock without paired states, 2 the speaker is taken
   Uses MIDICLK the way live programs do, only at random: notes, controllers,
   nonsense, seeds, pauses, live restarts. Prints how much it did and a hash of
   every answer, every status block and every sound state. */
#include <stdio.h>
#include <stdlib.h>
#define FAR _far
#define P FAR _pascal
typedef unsigned short WORD;
typedef unsigned long DWORD;
typedef long LONG;
typedef unsigned char BYTE;
extern WORD P MDOpen(WORD FAR *), P MDPush(WORD, DWORD, DWORD, DWORD), P MDCommit(WORD, DWORD, DWORD, WORD), P MDStart(WORD);
extern WORD P MDPump(WORD), P MDPause(WORD), P MDResume(WORD), P MDReset(WORD, DWORD), P MDClose(WORD), P MDStatus(WORD, void FAR *, WORD);
extern WORD P MDSeed(WORD, DWORD, DWORD, DWORD), P MDSeedBank(WORD, DWORD, DWORD, DWORD, WORD), P MDTiming(WORD, WORD);
extern WORD P MDClock(WORD, DWORD FAR *), P MDVoiceMode(WORD, WORD), P MDInstrumentBank(WORD, WORD), P MDDebug(WORD, WORD);
extern WORD P MDBeginLive(WORD, DWORD), P TCDebug(WORD);
extern void _cdecl Tick(void);
extern DWORD simCycles, states, statesHash;
extern WORD simPeriod, simLatch, simRunning, hashing, unpaired, speakerTaken;
static struct {
    WORD size, version, state, error, capacity, queued;
    DWORD generation, position, accepted, delivered;
    WORD minSpacingMs, psgTones, noiseVoices, flags;
    DWORD coalesced;
} info;
static DWORD seed, hash, at, mark, calls;
static WORD h, policy, trace;

static WORD any(WORD n)
{
    seed = seed * 1103515245UL + 12345UL;
    return (WORD)((seed >> 16) & 32767) % n;
}

static void put(DWORD v)
{
    hash ^= v;
    hash = (hash << 5) + (hash >> 27) + (hash << 1);
}

static void call(char *what, WORD r)
{
    put(r);
    ++calls;
    if (trace) {
        printf("%lu %s %u: %lu states %08lx at %lu\n", calls, what, r, states, statesHash, simCycles);
        fflush(stdout);
    }
}

static void status(void)
{
    WORD i;

    call("status", MDStatus(h, &info, sizeof(info)));
    for (i = 0; i < sizeof(info) / 2; ++i)
        put(((WORD *)&info)[i]);
    if (trace)
        printf("  state %u error %u queued %u position %lu accepted %lu delivered %lu\n", info.state, info.error,
            info.queued, info.position, info.accepted, info.delivered);
}

static void pass(WORD ms)
{
    DWORD end = simCycles + ms * 1193UL;

    while ((LONG)(end - simCycles) > 0) {
        if (!simRunning) {
            simCycles = end;
            break;
        }
        simCycles += simPeriod;
        simPeriod = simLatch;
        Tick();
    }
}

static DWORD message(void)
{
    static BYTE controls[] = {1, 7, 10, 11, 64, 64, 91, 93, 120, 121, 123, 0, 32, 5, 99};
    WORD s = 0x90, c = any(3) ? any(4) : any(16), a = any(5) ? 40 + any(50) : any(128), b = any(4) ? 1 + any(127) : 0;

    switch (any(12)) {
    case 0:
        s = 0xe0;
        a = any(128);
        b = any(128);
        break;
    case 1:
        s = 0xc0;
        a = any(128);
        b = 0;
        break;
    case 2: case 3:
        s = 0xb0;
        a = controls[any(15)];
        b = any(2) ? any(128) : any(2) ? 127 : 0;
        break;
    case 4: case 5: case 6:
        s = 0x80;
        break;
    case 7:
        if (!any(8))                    /* nonsense */
            return ((DWORD)any(32767) << 16) | any(32767);
    }
    if (!any(6)) {
        c = 9;
        a = 30 + any(56);
    }
    return (DWORD)(s | c) | ((DWORD)a << 8) | ((DWORD)b << 16);
}

static void push(DWORD generation)
{
    call("push", MDPush(h, generation, at, message()));
}

/* Notes that began before the start */
static void seeds(DWORD origin)
{
    WORD n = any(3) ? 0 : any(12);
    DWORD t = origin - (DWORD)any(3000);

    while (n--) {
        if (any(2))
            call("seed", MDSeed(h, info.generation, t, message()));
        else
            call("seed", MDSeedBank(h, info.generation, t, message(), any(3)));
        t += any(3) ? any(400) : 0;
        if ((LONG)(t - origin) > 0 && any(8))
            t = origin;
    }
}

static void restart(DWORD origin)
{
    status();
    seeds(origin);
    at = mark = origin;
}

static void step(void)
{
    DWORD t;
    WORD n, k = any(20);

    if (k < 9) {
        n = 1 + any(6);
        t = policy == 2 ? info.position + (any(3) ? 0 : any(120)) : at;
        if ((LONG)(t - at) > 0 || !any(40))
            at = t;
        while (n--) {
            push(any(200) ? info.generation : 0UL);
            if (any(2))
                at += policy ? any(60) : any(90);
        }
        if (at > mark && any(6)) {
            mark = at - (any(2) ? 1 : 0);
            call("commit", MDCommit(h, info.generation, mark, 0));
        }
    } else if (k == 9) {
        at += any(400);
        mark = at;
        call("commit", MDCommit(h, info.generation, at, 0));
    } else if (k < 14) {
        pass(any(120));
        call("pump", MDPump(h));
    } else if (k == 14)
        status();
    else if (k == 15) {
        if (info.state == 1)
            call("start", MDStart(h));
        status();
    } else if (k == 16) {
        if (any(3)) {
            call("clock", MDClock(h, &t));
            put(t);
        } else {
            call("pause", MDPause(h));
            pass(300);
            status();
            call("resume", MDResume(h));
        }
    } else if (k == 17) {
        if (any(2))
            return;
        t = info.position;
        call("live", MDBeginLive(h, t));
        restart(t);
        push(info.generation);
        mark = at + any(300);
        call("commit", MDCommit(h, info.generation, mark, !any(8)));
        call("start", MDStart(h));
        at = mark;
        status();
    } else if (k == 18) {
        if (any(12))
            call("bank", MDInstrumentBank(h, any(4)));
        else {
            call("end", MDCommit(h, info.generation, at, 1));
            pass(500);
            status();
        }
    } else if (!any(12)) {
        t = any(9999);
        call("reset", MDReset(h, t));
        restart(t);
    } else {
        n = any(5);
        if (n != 2)                     /* 2 counts the bytes to the chip */
            put(MDDebug(h, n));
        put(TCDebug(0));
        put(TCDebug(34));
    }
}

int main(int n, char **a)
{
    static WORD voices[] = {0, 1, 3, 2};
    WORD runs, steps, i;
    DWORD origin;

    if (n < 4)
        return 1;
    hash = seed = atol(a[1]);
    runs = atoi(a[2]);
    steps = atoi(a[3]);
    unpaired = n > 4 && a[4][0] == '1';
    speakerTaken = n > 4 && a[4][0] == '2';
    trace = n > 5;
    hashing = 1;
    while (runs--) {
        call("open", MDOpen(&h));
        status();
        policy = any(4) ? 2 : any(2);
        if (!any(3))
            call("voices", MDVoiceMode(h, voices[any(4)]));
        if (any(2))
            call("bank", MDInstrumentBank(h, any(5)));
        call("timing", MDTiming(h, policy));
        origin = 0;
        if (!any(3)) {
            origin = any(30000);
            call("reset", MDReset(h, origin));
        }
        restart(origin);
        for (i = 0; i < steps; ++i)
            step();
        status();
        call("close", MDClose(h));
        pass(50);
    }
    printf("%lu calls, %lu states, hash %08lx %08lx\n", calls, states, hash, statesHash);
    return 0;
}
