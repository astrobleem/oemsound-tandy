/* SPDX-License-Identifier: MIT
   BENCH song [bank [log [memory [speaker [O | stall]]]]]
     bank      0 Default, 1 Chamber
     log       1: every byte to the sound chip and every note for the speaker,
               with its time, goes to CHIP.BIN
     memory    0 plenty, 1 none (the song stays on disk), 2 little
     speaker   1: somebody else has it
     O         only open the song; a number: no service for 40 seconds from then
   The last line tells how the song ended. "played to its end" needs the player's
   own report of success, once, at the length of the song.
   Opens and plays a song through MCITNDY, with a service every 55 ms like the
   timer of Windows. The times are real ones from the timer chip: they count on
   an 8088 without the log. */
#include <stdio.h>
#include <stdlib.h>
#include <dos.h>
#include <conio.h>
#define FAR _far
#define PASCAL _pascal
typedef unsigned short WORD;
typedef unsigned long DWORD;
extern DWORD FAR PASCAL MciCommand(WORD, WORD, DWORD, DWORD);
extern WORD FAR PASCAL MciPump(void), FAR PASCAL MciBank(WORD, WORD), FAR PASCAL MciDebug(WORD), FAR PASCAL TCDebug(WORD);
extern void _cdecl Tick(void);
extern void chipFlush(void);
extern DWORD simCycles, states;
extern WORD simPeriod, simLatch, simRunning, memory, speakerTaken, notices, notice;
extern int chipFile;
#define SECOND 1193181UL
#define PERIOD 65536UL
#define BIOSTICKS (*(DWORD far *)0x0040006CL)
static struct {DWORD callback; WORD device; char far *type; char far *name; char far *alias;} op;
static struct {DWORD callback, result, item, track;} st;
static DWORD base, notify = 9;          /* any window */

/* us from the timer chip in mode 2 and the BIOS */
static DWORD us(void)
{
    WORD low, high, n;
    DWORD t;

    _asm cli
    outp(0x43, 0);
    low = inp(0x40);
    high = inp(0x40);
    t = BIOSTICKS;
    outp(0x20, 0x0a);
    if ((inp(0x20) & 1) && (high & 0x80))       /* it has just gone round */
        ++t;
    _asm sti
    n = 0 - (low | (high << 8));
    return (t - base) * 54925UL + (DWORD)n / 12UL * 10UL + (DWORD)(n % 12) * 10UL / 12UL;
}

static void timer(WORD mode)
{
    outp(0x43, mode);
    outp(0x40, 0);
    outp(0x40, 0);
}

static DWORD ask(DWORD what)
{
    st.item = what;
    MciCommand(op.device, 0x814, 0x100UL, (DWORD)(void far *)&st);
    return st.result;
}

int main(int n, char **a)
{
    DWORD t0, t1, t2, t3, t, r, next, sum = 0, most = 0, ticks = 0, stall = 0, longest;
    WORD waiting, least = 0xffff, playing, gaps;

    if (n < 2)
        return 1;
    memory = n > 4 ? atoi(a[4]) : 0;
    speakerTaken = n > 5 ? atoi(a[5]) : 0;
    if (n > 3 && a[3][0] == '1' && _dos_creat("CHIP.BIN", 0, &chipFile))
        return 1;
    timer(0x34);
    base = BIOSTICKS;
    op.type = (char far *)523UL;
    op.name = a[1];
    t0 = us();
    r = MciCommand(0, 0x803, 0x3200UL, (DWORD)(void far *)&op);
    t1 = us();
    if (r) {
        printf("open %lu\n", r);
        return 2;
    }
    if (n > 6 && a[6][0] == 'O') {
        printf("length %lu, %u events\n", ask(1), MciDebug(1));
        MciCommand(op.device, 0x804, 0UL, 0UL);
        return 0;
    }
    if (n > 6)
        stall = atol(a[6]) * SECOND;
    if (n > 2)
        MciBank(op.device, (WORD)atoi(a[2]));
    t2 = us();
    r = MciCommand(op.device, 0x806, 1UL, (DWORD)(void far *)&notify);
    t3 = us();
    if (r) {
        printf("play %lu\n", r);
        return 3;
    }
    waiting = TCDebug(0);
    longest = (ask(1) / 1000 + 120) * SECOND;
    next = simCycles + PERIOD;
    do {
        if (simRunning) {
            simCycles += simPeriod;
            simPeriod = simLatch;
            Tick();
        } else
            simCycles += PERIOD;
        ++ticks;
        playing = 1;
        if (stall && simCycles >= stall && simCycles < stall + 40UL * SECOND)
            next = simCycles + PERIOD;
        else if ((long)(simCycles - next) >= 0) {
            next += PERIOD;
            t = us();
            MciPump();
            t = us() - t;
            sum += t;
            if (t > most)
                most = t;
            if (TCDebug(1) && TCDebug(0) < least)
                least = TCDebug(0);
            playing = ask(4) == 526UL;
        }
    } while (playing && simCycles < longest);
    gaps = MciDebug(9);
    t = ask(2);
    printf("%s: %lu ms of music\n", a[1], ask(1));
    printf("open %lu ms, start %lu ms with %u states ready\n", (t1 - t0) / 1000, (t3 - t2) / 1000, waiting);
    printf("service %lu ms in all, longest %lu ms, never less than %u states\n", sum / 1000, most / 1000, least);
    printf("%lu states, %lu interrupts\n", states, ticks);
    MciCommand(op.device, 0x804, 0UL, 0UL);
    if (playing)
        printf("never ended\n");
    else if (notices == 1 && notice == 1 && t == st.result)
        printf("played to its end, %u gaps\n", gaps);
    else
        printf("stopped: report %u, %u times, at %lu ms\n", notice, notices, t);
    chipFlush();
    if (chipFile >= 0)
        _dos_close(chipFile);
    timer(0x36);
    return 0;
}
