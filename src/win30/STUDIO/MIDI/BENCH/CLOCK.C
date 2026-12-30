/* SPDX-License-Identifier: MIT
   CLOCK seed runs steps [mode [trace]]
     mode      0 the speaker is free, 2 it is taken
   Uses RAWCLK the way Beats, Effects and the VGM, MOD, TND and SND players do,
   only at random: complete frames, raw bursts, both with the speaker, pauses,
   DOS in between, late interrupts. Paired states are LIVE's job. Prints a hash
   of every answer and of every byte to the chip with its time. */
#include <stdio.h>
#include <stdlib.h>
#define FAR _far
#define PASCAL _pascal
typedef unsigned short WORD;
typedef unsigned long DWORD;
typedef long LONG;
typedef unsigned char BYTE;
#include "TIMECLK.H"
#include "TCBURST.H"
#include "TCXBASS.H"
extern void _cdecl Tick(void), _cdecl TCBassSuspend(void);
extern DWORD simCycles, chipHash, chipBytes;
extern WORD simPeriod, simLatch, simRunning, hashing, speakerTaken;
static DWORD seed, hash, at, calls;
static WORD kind, trace;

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

static WORD call(char *what, WORD r)
{
    put(r);
    ++calls;
    if (trace) {
        printf("%lu %s %u: %lu bytes %08lx at %lu\n", calls, what, r, chipBytes, chipHash, simCycles);
        fflush(stdout);
    }
    return r;
}

static void pass(WORD ticks)
{
    while (ticks--) {
        if (!simRunning) {
            simCycles += 9546UL;
            continue;
        }
        simCycles += simPeriod;
        if (!any(400))
            simCycles += any(30000);            /* somebody held it up */
        simPeriod = simLatch;
        Tick();
    }
}

static void frame(TCFRAME *f)
{
    WORD i;

    f->at = at;
    for (i = 0; i < 3; ++i)
        f->p[i] = any(30) ? 1 + any(1023) : any(1100);
    f->volume = (any(256) << 8) | any(256);
    f->noise = any(60) ? any(8) : 9;
    f->mask = any(4) ? 15 : any(17);
}

static void push(void)
{
    static TCFRAME f;
    static TCXFRAME xf;
    static TCBURST b;
    static TCXBURST xb;
    WORD i;

    at += any(50) ? 9546UL + (any(3) ? any(9000) : any(32000) * 4UL) : any(9000);
    if (kind < 2) {
        frame(&f);
        call("push", TCPush(&f));
    } else if (kind == 2) {
        frame(&xf.frame);
        xf.pitDivisor = any(3) ? any(20000) : 0;
        call("push", TCXFramePush(&xf));
    } else if (kind == 3) {
        b.at = at;
        b.count = any(60) ? any(17) : 17;
        for (i = 0; i < TCB_WRITES; ++i)
            b.data[i] = (BYTE)any(256);
        call("push", TCBPush(&b));
    } else {
        xb.at = at;
        xb.count = any(17);
        for (i = 0; i < TCB_WRITES; ++i)
            xb.data[i] = (BYTE)any(256);
        xb.pitDivisor = any(3) ? any(20000) : 0;
        call("push", TCXPush(&xb));
    }
}

static void step(void)
{
    static WORD silent[] = {0, 1, 2, 5, 6, 7, 8, 9, 10, 11, 12, 17, 18, 22, 23, 24, 25, 26, 27, 28, 29, 30, 31, 32, 33, 34, 35, 36, 37};
    static TCFRAME f;
    WORD n = any(24);

    if (n < 9) {
        n = 1 + any(12);
        while (n--)
            push();
    } else if (n < 15)
        pass(1 + any(10));
    else if (n == 15) {
        if (!TCDebug(9))
            call("start", TCStart());
        else if (!TCDebug(1))
            call("again", TCRearm());
    } else if (n == 16) {
        if (!call("pause", TCPause())) {
            pass(any(9));
            call("go on", TCUnpause());
        }
    } else if (n == 17) {                       /* DOS takes the machine */
        TCBassSuspend();
        simRunning = 0;
        pass(any(9));
        call("resume", TCResume());
    } else if (n == 18)
        put(TCClock());
    else if (n == 19)
        call("speaker", TCXSetBass(any(2)));
    else if (n == 20)
        call("rebase", TCBRebase((DWORD)any(20000) * any(100)));
    else if (n == 21 && !any(5)) {
        call("flush", TCFlush());
        at = 0;
    } else if (n == 22 && !any(12)) {
        call("end", kind < 3 ? TCEnd() : TCBEnd());
        pass(50);
    } else if (n == 23 && kind < 2) {
        frame(&f);
        f.at = 0;
        f.mask = 15;
        if (!call("live", TCLiveApply(&f)))
            at = 0;
    } else {
        n = silent[any(sizeof(silent) / 2)];
        put(TCDebug(n));
        put(TCMask());
    }
}

int main(int n, char **a)
{
    WORD runs, steps, i;

    if (n < 4)
        return 1;
    hash = seed = atol(a[1]);
    runs = atoi(a[2]);
    steps = atoi(a[3]);
    speakerTaken = n > 4 && a[4][0] == '2';
    trace = n > 5;
    hashing = 1;
    while (runs--) {
        kind = any(5);
        call("open", kind == 0 ? TCOpen() : kind < 3 ? TCWideOpen() : kind == 3 ? TCBOpen() : TCXOpen(any(4) != 0));
        if (kind == 2)
            call("mode", TCXFrameMode(any(4) != 0));
        at = 0;
        for (i = 0; i < steps; ++i)
            step();
        call("close", TCClose());
        pass(3);
    }
    printf("%lu calls, %lu bytes, hash %08lx %08lx\n", calls, chipBytes, hash, chipHash);
    return 0;
}
