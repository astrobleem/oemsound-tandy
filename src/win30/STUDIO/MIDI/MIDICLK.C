/* SPDX-License-Identifier: MIT
   Copyright (c) 2026 OpenAI, for the published driver this comes from;
   Copyright (c) 2026 Windows XT contributors, for the changes.
   MIDICLK.DLL of the Studio kit: takes MIDI messages with times and hands
   finished sound states to the clock in RAWCLK.DLL. The interface and the
   states are those of experimental/WINLIB30/SOURCE/MIDICLK.C; only the work
   behind them is arranged for an 8088. Nothing here runs in the interrupt. */
#define WINVER 0x0300
#define MD_IMPLEMENTATION
#include <windows.h>
#include "MDAPI.H"
#include "MIDISYN.H"
#include "MIDIMSG.H"
#include "LTMATH.H"
#include "TIMECLK.H"
#include "TCBURST.H"
#include "TCXBASS.H"

typedef WORD (FAR PASCAL *ZERO)(void);
typedef WORD (FAR PASCAL *PUT)(TCFRAME FAR *);
typedef WORD (FAR PASCAL *DEBUG)(WORD);
typedef DWORD (FAR PASCAL *CLOCK)(void);
typedef WORD (FAR PASCAL *PAIRCAPS)(WORD, TCXPAIRINFO FAR *, WORD);
typedef WORD (FAR PASCAL *PAIRPUT)(TCXPAIR FAR *);
typedef WORD (FAR PASCAL *FRAMEMODE)(WORD);

#define RING 1024U
#define GAP 8UL                 /* ms between two states */
#define STEP 55UL               /* ms per step of the envelopes */
#define WAIT 2                  /* needs later events first */

typedef struct {
    DWORD at;
    WORD status;
    BYTE a, b;
} EVENT;
static EVENT events[RING];
static EVENT *eventHead, *eventTail;    /* next to play, next to fill */
static WORD ecount;
static WORD carried[RING];              /* events in each state on its way */
static WORD ahead, acount, frameEvents, lastSent;

static TCXPAIR pair;                    /* the state being made */
static TCXPAIRINFO pairCaps;
static MDINFO info;
static WORD paired;                     /* speaker and fallback, or PSG only */
static HTASK owner;
static WORD handle, serial = 1;
static WORD haveFrame, pending, eof, sealed, started, haveTime, committed;
static WORD policy, seeded, voiceFlags, livePending, instrumentBank;
static DWORD origin, when, watermark, lastAt, nextAt, seedAt, lastOutput;
static DWORD lastClock, fraction, clockMS;
static DWORD stepNumber, stepEnd;       /* envelope step that `when` is in */
static DWORD cycleMs, cycles;           /* PIT cycles at cycleMs... */
static WORD cycleRest;                  /* ...and 600ths of a cycle */

static HMODULE raw, pin;
static char path[144];
static ZERO ropen, rstart, rclose, rend, rresume, rpause, runpause, rflush;
static ZERO rrearm, rmask, rstatus;
static PUT rput, rlive;
static PAIRCAPS rpaircaps;
static PAIRPUT rpairput, rpairlive;
static FRAMEMODE rframeMode, rsetbass;
static DEBUG rd;
static CLOCK rc;

static WORD valid(WORD h)
{
    return owner && h == handle && owner == GetCurrentTask();
}

#define RAWPROC(type, n) ((type)GetProcAddress(raw, (LPSTR)(n)))
static WORD load(void)
{
    WORD n, i, last = 0;

    n = GetModuleFileName(GetModuleHandle("MIDICLK"), path, sizeof(path));
    if (!n || n >= sizeof(path) - 13)
        return 1;
    pin = LoadLibrary(path);
    if (pin < 32) {
        pin = 0;
        return 1;
    }
    for (i = 0; i < n; ++i)
        if (path[i] == '\\' || path[i] == '/')
            last = i + 1;
    lstrcpy(path + last, "RAWCLK.DLL");
    raw = LoadLibrary(path);
    if (raw < 32) {
        raw = 0;
        return 1;
    }
    rput = RAWPROC(PUT, 2L);
    rstart = RAWPROC(ZERO, 3L);
    rend = RAWPROC(ZERO, 4L);
    rclose = RAWPROC(ZERO, 5L);
    rd = RAWPROC(DEBUG, 6L);
    rresume = RAWPROC(ZERO, 11L);
    rc = RAWPROC(CLOCK, 12L);
    ropen = RAWPROC(ZERO, 13L);
    rpause = RAWPROC(ZERO, 14L);
    runpause = RAWPROC(ZERO, 15L);
    rflush = RAWPROC(ZERO, 16L);
    rrearm = RAWPROC(ZERO, 17L);
    rmask = RAWPROC(ZERO, 18L);
    rlive = RAWPROC(PUT, 19L);
    rsetbass = RAWPROC(FRAMEMODE, 27L);
    rstatus = RAWPROC(ZERO, 28L);
    rframeMode = RAWPROC(FRAMEMODE, 29L);
    rpaircaps = RAWPROC(PAIRCAPS, 34L);
    rpairput = RAWPROC(PAIRPUT, 35L);
    rpairlive = RAWPROC(PAIRPUT, 36L);
    return !(rput && rstart && rend && rclose && rd && rresume && rc && ropen &&
             rpause && runpause && rflush && rrearm && rmask);
}

static void unload(void)
{
    HMODULE p = pin;

    if (raw)
        FreeLibrary(raw);
    raw = pin = 0;
    if (p)
        FreeLibrary(p);
}

/* A clock without paired states plays the ordinary three tones and noise. */
static WORD pairMode(void)
{
    if (!rpaircaps || !rpairput || !rpairlive || !rframeMode || !rsetbass || !rstatus)
        return 0;
    if (rpaircaps(TCXP_VERSION, &pairCaps, sizeof(pairCaps)) ||
            pairCaps.size != sizeof(pairCaps) || pairCaps.version != TCXP_VERSION ||
            pairCaps.features != (TCXP_SHARED_NOISE | TCXP_ATOMIC_LIVE | TCXP_FALLBACK) ||
            pairCaps.frameBytes != sizeof(TCXPAIR) || pairCaps.minDivisor != 151U ||
            pairCaps.maxDivisor != 65535U || pairCaps.reserved)
        return 0;
    return rframeMode(1) == 0;
}

static void init(DWORD at)
{
    MSReset(paired ? 2 : 1, paired ? MS_SPEAKER : MS_FOLD);
    MSBank(instrumentBank);
    MSFlags(voiceFlags);
    eventHead = eventTail = events;
    livePending = ecount = ahead = acount = pending = eof = sealed = 0;
    lastSent = haveTime = committed = seeded = haveFrame = 0;
    origin = when = watermark = lastAt = clockMS = lastOutput = at;
    lastClock = fraction = 0;
    stepNumber = 0;
    stepEnd = at + STEP;
    cycleMs = cycles = 0;
    cycleRest = 0;
    info.state = MD_OPEN;
    info.flags = (voiceFlags << 8) | policy;
    info.error = info.queued = 0;
    info.position = at;
    info.accepted = info.delivered = info.coalesced = 0;
    if (!++info.generation)
        info.generation = 1;
}

/* Bring the position up to the clock: 3579545 PIT cycles are 3000 ms. */
static void update(void)
{
    DWORD d, n, r;
    WORD sent;

    if (info.state != MD_RUNNING)
        return;
    r = rc();
    d = r - lastClock;
    if (d) {
        lastClock = r;
        do {
            n = d > 1000000UL ? 1000000UL : d;
            d -= n;
            r = n * 3000UL + fraction;
            n = lt_clock_div(r);
            clockMS += n;
            fraction = r - n * 3579545UL;
        } while (d);
        info.position = clockMS;
        if (eof && (LONG)(clockMS - watermark) > 0)
            info.position = watermark;
    }
    sent = rd(2);
    while (lastSent != sent) {
        ++lastSent;
        if (acount) {
            info.delivered += carried[ahead];
            ahead = (ahead + 1) & (RING - 1);
            --acount;
        }
    }
}

/* floor(ms * 3579545 / 3000), which is ms * (1193 + 109/600). Times only go
   forward, mostly by a few ms, so the last result is the starting point. */
static DWORD cyclesAt(DWORD ms)
{
    DWORD d = ms - cycleMs, n;

    cycleMs = ms;
    while (d >= 600UL) {
        n = lt_div16(d > 1000000UL ? 1000000UL : d, 600);
        cycles += n * (600UL * 1193UL + 109UL);
        d -= n * 600UL;
    }
    d = d * 109UL + cycleRest + (d * 1193UL * 600UL);
    n = lt_div16(d, 600);
    cycles += n;
    cycleRest = (WORD)(d - n * 600UL);
    return cycles;
}

static WORD volumes(MSSET *s)
{
    return (BYTE)(s->voice[0].volume | (s->voice[1].volume << 4)) |
        ((WORD)(s->voice[2].volume | (s->voice[3].volume << 4)) << 8);
}

/* Make the next state in `pair`: 0 made, WAIT, or 1 for an error. */
static WORD build(void)
{
    EVENT *e = eventHead;
    DWORD out;
    WORD lead;

    if (ecount && (LONG)(e->at - when) < 0)
        when = e->at;
    if (policy != 2 && haveFrame && (LONG)(when - lastOutput) < (LONG)GAP)
        when = lastOutput + GAP;
    if (!eof && (!haveTime || (LONG)(when - watermark) > 0 || watermark - when < GAP))
        return WAIT;
    if (ecount && (LONG)(e->at - when) > 0 && e->at - when < GAP) {
        when = e->at;
        if (!eof && ((LONG)(when - watermark) > 0 || watermark - when < GAP))
            return WAIT;
    }
    if ((LONG)(when - stepEnd) >= 0) {
        if (when - stepEnd < 4UL * STEP)
            do {
                stepEnd += STEP;
                ++stepNumber;
            } while ((LONG)(when - stepEnd) >= 0);
        else {
            stepNumber = MSStep(when - origin);
            stepEnd = origin + (stepNumber + 1UL) * STEP;
        }
    }
    MSRender(stepNumber);
    frameEvents = 0;
    if (ecount && (LONG)(e->at - when) <= 0) {
        do {
            MSApply(stepNumber, e->status, e->a, e->b);
            if (e->at != when)
                ++info.coalesced;
            if (++e == &events[RING])
                e = events;
            ++frameEvents;
        } while (--ecount && (LONG)(e->at - when) <= 0);
        eventHead = e;
        MSRender(stepNumber);
    }

    out = when;
    if (policy == 2) {
        update();
        lead = !haveFrame || (LONG)(lastOutput - clockMS) < 120L ? 250 : 8;
        if (info.state == MD_RUNNING && (LONG)(out - clockMS) < (LONG)lead)
            out = clockMS + lead;
        if (haveFrame && (LONG)(out - lastOutput) < (LONG)GAP)
            out = lastOutput + GAP;
        pair.frame.at = cyclesAt(out - origin);
    } else
        /* The first state is always due at once. With a first event at 1 to
           7 ms the clock would set out too late and find two states due. */
        pair.frame.at = haveFrame ? cyclesAt(out - origin) : 0UL;
    lastOutput = out;

    pair.frame.p[0] = msSet[0].voice[0].p;
    pair.frame.p[1] = msSet[0].voice[1].p;
    pair.frame.p[2] = msSet[0].voice[2].p;
    pair.frame.volume = volumes(&msSet[0]);
    pair.frame.noise = msNoise;
    pair.frame.mask = 15;
    if (paired) {
        pair.fallbackP[0] = msSet[1].voice[0].p;
        pair.fallbackP[1] = msSet[1].voice[1].p;
        pair.fallbackP[2] = msSet[1].voice[2].p;
        pair.fallbackVolume = volumes(&msSet[1]);
        pair.pitDivisor = msSet[0].speakerDivisor;
        pair.flags = msSet[0].speakerFallback ? TCXP_FORCE_FOLD : 0;
    }
    pending = 1;
    if (eof && (LONG)(when - watermark) >= 0) {
        pair.frame.volume = pair.fallbackVolume = 65535U;
        pair.pitDivisor = pair.flags = 0;
        sealed = 1;
        nextAt = when;
        return 0;
    }
    nextAt = stepEnd;
    if (ecount && (LONG)(e->at - stepEnd) < (LONG)GAP)
        nextAt = e->at;
    if (policy != 2 && (LONG)(nextAt - when) < (LONG)GAP)
        nextAt = when + GAP;
    if (eof && (LONG)(nextAt - watermark) > 0) {
        nextAt = watermark;
        if (policy != 2 && (LONG)(nextAt - when) < (LONG)GAP)
            nextAt = when + GAP;
    }
    return 0;
}

static WORD fill(WORD budget)
{
    WORD r;

    while (budget--) {
        if (acount == RING)
            return 0;
        if (!pending) {
            if (sealed)
                return 0;
            r = build();
            if (r == WAIT)
                return 0;
            if (r)
                return 1;
        }
        r = paired ? rpairput(&pair) : rput(&pair.frame);
        if (r == 2)
            return 0;
        if (r)
            return 1;
        haveFrame = 1;
        carried[(ahead + acount) & (RING - 1)] = frameEvents;
        ++acount;
        pending = 0;
        when = nextAt;
        if (sealed)
            return rend() ? 1 : 0;
    }
    return 0;
}

static WORD failed(void)
{
    info.error = MD_IO;
    info.state = MD_FAILED;
    return MD_IO;
}

WORD MDAPI MDOpen(WORD FAR *out)
{
    if (!out)
        return MD_BAD;
    if (owner)
        return MD_BUSY;
    if (load()) {
        unload();
        return MD_IO;
    }
    if (ropen()) {
        unload();
        return MD_BUSY;
    }
    paired = pairMode();
    owner = GetCurrentTask();
    handle = serial++;
    if (!serial)
        serial = 1;
    info.size = sizeof(info);
    info.version = MD_VERSION;
    info.capacity = RING;
    info.minSpacingMs = (WORD)GAP;
    info.psgTones = 3;
    info.noiseVoices = 1;
    info.flags = 0;
    started = policy = 0;
    voiceFlags = 1;
    instrumentBank = MD_BANK_DEFAULT;
    init(0);
    *out = handle;
    return 0;
}

WORD MDAPI MDPush(WORD h, DWORD gen, DWORD at, DWORD msg)
{
    if (!valid(h))
        return MD_BUSY;
    if (gen != info.generation)
        return MD_STALE;
    if (policy != 2 && info.state == MD_RUNNING) {
        /* A thousand cycles are less than a ms: far ahead needs no exact time. */
        if ((LONG)(at - clockMS) < 16L || (at - clockMS - 16UL) < (rc() - lastClock) >> 10)
            update();
        if ((LONG)(at - clockMS) < (LONG)GAP)
            return MD_LATE;
    }
    if (eof || info.error || (LONG)(at - origin) < 0)
        return MD_BAD;
    if (committed && ((LONG)(at - watermark) < 0 || (at == watermark && (LONG)(when - at) > 0)))
        return MD_BAD;
    if (haveTime && at != lastAt) {
        if ((LONG)(at - lastAt) < 0)
            return MD_BAD;
        if (policy == 0 && at - lastAt < GAP)
            return MD_SPACING;
    }
    if (ecount == RING)
        return MD_FULL;
    if (!MSValidMessage(msg, 1))
        return MD_BAD;
    eventTail->at = at;
    eventTail->status = (WORD)msg & 255;
    eventTail->a = HIBYTE((WORD)msg);
    eventTail->b = LOBYTE(HIWORD(msg));
    if (++eventTail == &events[RING])
        eventTail = events;
    ++ecount;
    lastAt = at;
    haveTime = 1;
    ++info.accepted;
    return 0;
}

WORD MDAPI MDCommit(WORD h, DWORD gen, DWORD through, WORD flags)
{
    if (!valid(h))
        return MD_BUSY;
    if (gen != info.generation)
        return MD_STALE;
    if (eof || flags > 1 || (LONG)(through - watermark) < 0 || (LONG)(through - origin) < 0)
        return MD_BAD;
    if ((flags & MD_EOF) && haveTime && (LONG)(through - lastAt) < 0)
        return MD_BAD;
    watermark = through;
    committed = 1;
    if (flags & MD_EOF)
        eof = 1;
    return 0;
}

WORD MDAPI MDStart(WORD h)
{
    if (!valid(h))
        return MD_BUSY;
    if (info.state != MD_OPEN)
        return MD_BAD;
    if (livePending) {
        if (build() || !pending)
            return MD_IO;
        if (paired ? rpairlive(&pair) : rlive(&pair.frame))
            return MD_BUSY;
        haveFrame = 1;
        ahead = 0;
        carried[0] = frameEvents;
        acount = 1;
        pending = 0;
        when = nextAt;
        if (paired && sealed) {
            if (rend())
                return MD_IO;
        } else if (fill(RING - 1))
            return failed();
        if (paired) {
            if (!rd(7)) {
                if (!started ? rstart() : !rd(1) && rrearm())
                    return MD_BUSY;
                started = 1;
            }
        } else if (!started) {
            if (rstart())
                return MD_BUSY;
            started = 1;
        }
        /* A silent live end did not start a clock. One that exists stays
           known across a reset, so that its timer can be armed again. */
        livePending = 0;
        info.state = MD_RUNNING;
        return 0;
    }
    if (fill(RING) || !acount)
        return MD_IO;
    if (started ? rrearm() : rstart())
        return MD_BUSY;
    started = 1;
    info.state = MD_RUNNING;
    return 0;
}

WORD MDAPI MDPump(WORD h)
{
    WORD status;

    if (!valid(h))
        return MD_BUSY;
    update();
    if (info.state == MD_PAUSED || info.state == MD_OPEN)
        return 0;
    if (rd(6))
        return failed();
    if (rd(7)) {
        info.state = MD_DONE;
        info.position = watermark;
        return 0;
    }
    if (paired && info.state == MD_RUNNING) {
        status = rstatus();
        if ((status == TCX_BUSY || status == TCX_UNAVAILABLE) && rsetbass(1))
            return failed();
    }
    if (rd(1) && !rd(20) && rresume())
        return failed();
    return fill(256) ? failed() : 0;
}

WORD MDAPI MDPause(WORD h)
{
    if (!valid(h) || info.state != MD_RUNNING)
        return MD_BAD;
    update();
    if (rpause())
        return MD_BUSY;
    info.state = MD_PAUSED;
    return 0;
}

WORD MDAPI MDResume(WORD h)
{
    if (!valid(h) || info.state != MD_PAUSED)
        return MD_BAD;
    if (runpause())
        return MD_BUSY;
    info.state = MD_RUNNING;
    return 0;
}

WORD MDAPI MDReset(WORD h, DWORD at)
{
    if (!valid(h) || rflush())
        return MD_BUSY;
    init(at);
    return 0;
}

WORD MDAPI MDClose(WORD h)
{
    if (!valid(h) || rclose())
        return MD_BUSY;
    owner = 0;
    handle = started = paired = 0;
    unload();
    return 0;
}

WORD MDAPI MDStatus(WORD h, MDINFO FAR *out, WORD size)
{
    if (!valid(h))
        return MD_BUSY;
    if (!out || size < sizeof(info))
        return MD_BAD;
    MDPump(h);
    info.queued = ecount;
    *out = info;
    return 0;
}

int MDAPI WEP(int reason)
{
    return 1;
}

WORD MDAPI MDSeedBank(WORD h, DWORD gen, DWORD at, DWORD msg, WORD bank)
{
    DWORD step;

    if (!valid(h))
        return MD_BUSY;
    if (gen != info.generation)
        return MD_STALE;
    if (bank > MD_BANK_REFERENCE || info.state != MD_OPEN || haveTime || committed || acount ||
            (LONG)(at - origin) > 0 || (seeded && (LONG)(at - seedAt) < 0) ||
            !MSValidMessage(msg, 1))
        return MD_BAD;
    step = MSStep(at - origin);
    MSBank(bank);
    MSRender(step);
    MSApply(step, (WORD)msg & 255, HIBYTE((WORD)msg), LOBYTE(HIWORD(msg)));
    MSRender(step);
    MSBank(instrumentBank);
    seeded = 1;
    seedAt = at;
    return 0;
}

WORD MDAPI MDSeed(WORD h, DWORD gen, DWORD at, DWORD msg)
{
    return MDSeedBank(h, gen, at, msg, instrumentBank);
}

WORD MDAPI MDInstrumentBank(WORD h, WORD bank)
{
    if (!valid(h))
        return MD_BUSY;
    if (MSBank(bank))
        return MD_BAD;
    instrumentBank = bank;
    return 0;
}

WORD MDAPI MDInstrumentBanks(void)
{
    return 4;
}

WORD MDAPI MDTiming(WORD h, WORD mode)
{
    if (!valid(h))
        return MD_BUSY;
    if (info.state != MD_OPEN || haveTime || committed || mode > 2)
        return MD_BAD;
    policy = mode;
    info.flags = (voiceFlags << 8) | mode;
    return 0;
}

DWORD MDAPI MDVersion(void)
{
    return 0x00080100UL;
}

WORD MDAPI MDClock(WORD h, DWORD FAR *out)
{
    if (!valid(h))
        return MD_BUSY;
    if (!out)
        return MD_BAD;
    update();
    *out = clockMS;
    return 0;
}

WORD MDAPI MDVoiceMode(WORD h, WORD flags)
{
    if (!valid(h))
        return MD_BUSY;
    if (info.state != MD_OPEN || haveTime || committed || flags == 2 || (flags & ~3))
        return MD_BAD;
    voiceFlags = flags;
    MSFlags(flags);
    info.flags = (flags << 8) | policy;
    return 0;
}

WORD MDAPI MDDebug(WORD h, WORD q)
{
    if (!valid(h))
        return 0xffff;
    switch (q) {
    case 0: return rmask();
    case 1: return 1;
    case 2: return rd(12);
    case 3: return rd(6);
    case 4: return instrumentBank;
    }
    return 0xffff;
}

/* The clock keeps running while the owner stages seeds and events. MDStart
   replaces the prepared states and sends the first one at once; MDReset or
   MDClose give up the staging with the ordinary mute and flush. */
WORD MDAPI MDBeginLive(WORD h, DWORD at)
{
    if (!valid(h))
        return MD_BUSY;
    if ((paired ? !rpairlive : !rlive) || info.state == MD_PAUSED ||
            info.state == MD_FAILED || info.state == MD_DONE)
        return MD_BAD;
    init(at);
    livePending = 1;
    return 0;
}
