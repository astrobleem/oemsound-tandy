/* SPDX-License-Identifier: MIT
   Copyright (c) 2026 OpenAI, for the published driver this comes from;
   Copyright (c) 2026 Windows XT contributors, for the changes.
   From MIDI events to the sound states that RAWCLK.DLL plays on time.

   The published driver sent every event through MIDICLK.DLL, whose queue is
   made for music that is still being played, and computed up to 1024 states
   before the first note. The end of a file is known: here each event goes into
   the synthesizer once, the first seconds are ready at once, and the reserve
   grows with every timer message until RAWCLK has its 1024 states as well.

   The states and their times are those of MIDICLK.DLL with MDTiming(h, 1): one
   at every event and every 55 ms step of the envelopes, never two within 8 ms.
   States that nobody could tell from the one before are left out. */
#define WINVER 0x0300
#include <windows.h>
#include "SMF.H"
#include "SONG.H"
#include "MIDISYN.H"
#include "MIDISKIP.H"
#include "LTMATH.H"
#include "TIMECLK.H"
#include "TCBURST.H"
#include "TCXBASS.H"

#define HEAD_START 3000U        /* ms ready before the first note */
#define LOW        1500U        /* below this, catch up at once */
#define PLENTY    20000U        /* the reserve to build up quickly */
#define ENOUGH    40000U        /* no more than this, even with nothing else to do */
#define SLICE       150U        /* ms of music at a time */
#define MOST        400U        /* and at most when there is no hurry */
#define GAP           8U        /* ms between two states */
#define STEP         55U        /* ms per step of the envelopes */
#define ALIVE       400U        /* ms: the clock wants a state every second */
#define NEVER     65535U
#define RAN_DRY       4         /* RAWCLK: no state for a second */

typedef WORD (FAR PASCAL *ZERO)(void);
typedef WORD (FAR PASCAL *PUT)(TCFRAME FAR *);
typedef WORD (FAR PASCAL *DEBUG)(WORD);
typedef DWORD (FAR PASCAL *CLOCK)(void);
typedef WORD (FAR PASCAL *PAIRCAPS)(WORD, TCXPAIRINFO FAR *, WORD);
typedef WORD (FAR PASCAL *PAIRPUT)(TCXPAIR FAR *);
typedef WORD (FAR PASCAL *FRAMEMODE)(WORD);
static ZERO ropen, rstart, rclose, rend, rresume, rpause, runpause, rstatus;
static ZERO rflush, rrearm;
static PUT rput;
static PAIRCAPS rpaircaps;
static PAIRPUT rpairput;
static FRAMEMODE rframeMode, rsetbass;
static DEBUG rd;
static CLOCK rc;

static HMODULE raw;
static char path[144];
static WORD opened, paused, failedWith, pumps, gaps, bank;

static SMF_EVENT next;          /* not played yet */
static WORD haveNext;
static DWORD songLength;

static TCXPAIR pair;            /* the state being made */
static WORD paired;             /* speaker and fallback, or PSG only */
static WORD pending, sealed;
static WORD first;              /* the next state is the clock's first one */
static DWORD when;              /* ms of the last state made */
static WORD stepNumber, stepLeft;       /* its envelope step, ms to the next */
static DWORD cycles;            /* the same time in PIT cycles... */
static DWORD origin;            /* cycles when the clock was at zero */
static WORD cycleRest;          /* ...and 600ths of a cycle */
static WORD silentFor;          /* ms since a state was handed on */

DWORD songPlayed;             /* ms played */
static DWORD lastPosition, lastClock, fraction;

/* ---- the clock ---- */
#define RAWPROC(type, n) ((type)GetProcAddress(raw, (LPSTR)(n)))
static WORD load(void)
{
    WORD n, i, last = 0;

    n = GetModuleFileName(GetModuleHandle("MCITNDY"), path, sizeof(path));
    if (!n || n >= sizeof(path) - 13)
        return 1;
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
    rsetbass = RAWPROC(FRAMEMODE, 27L);
    rstatus = RAWPROC(ZERO, 28L);
    rframeMode = RAWPROC(FRAMEMODE, 29L);
    rpaircaps = RAWPROC(PAIRCAPS, 34L);
    rpairput = RAWPROC(PAIRPUT, 35L);
    return !(rput && rstart && rend && rclose && rd && rresume && rc && ropen &&
             rpause && runpause && rflush && rrearm);
}

/* A clock without paired states plays the ordinary three tones and noise. */
static WORD pairMode(void)
{
    static TCXPAIRINFO caps;

    if (!rpaircaps || !rpairput || !rframeMode || !rsetbass || !rstatus)
        return 0;
    if (rpaircaps(TCXP_VERSION, &caps, sizeof(caps)) ||
            caps.size != sizeof(caps) || caps.version != TCXP_VERSION ||
            caps.features != (TCXP_SHARED_NOISE | TCXP_ATOMIC_LIVE | TCXP_FALLBACK) ||
            caps.frameBytes != sizeof(TCXPAIR) || caps.minDivisor != 151U ||
            caps.maxDivisor != 65535U || caps.reserved)
        return 0;
    return rframeMode(1) == 0;
}

/* Bring the position up to the clock: 3579545 PIT cycles are 3000 ms. */
static void update(void)
{
    DWORD d, n, now;

    now = rc();
    d = now - lastClock;
    lastClock = now;
    while (d) {
        n = d > 1000000UL ? 1000000UL : d;
        d -= n;
        now = n * 3000UL + fraction;
        n = lt_clock_div(now);
        songPlayed += n;
        fraction = now - n * 3579545UL;
    }
}

/* ---- the states ---- */
/* The next event that the synthesizer knows: 0, or 1 for a broken file. */
static WORD fetch(void)
{
    int r;

    do {
        r = smf_next(&next);
        if (r <= 0) {
            haveNext = 0;
            return r < 0;
        }
        /* Most are notes, which need no closer look. */
    } while ((next.status > 0x9f || next.status == 0x99) &&
        MSSkipMessage(MAKELONG(next.status | (next.data1 << 8), next.data2)));
    haveNext = 1;
    return 0;
}

static WORD volumes(MSSET *s)
{
    return (BYTE)(s->voice[0].volume | (s->voice[1].volume << 4)) |
        ((WORD)(s->voice[2].volume | (s->voice[3].volume << 4)) << 8);
}

static WORD until(DWORD ms)
{
    ms -= when;
    return HIWORD(ms) ? NEVER : LOWORD(ms);
}

/* Go on to the next state and leave it in `pair`; 1 for a broken file. */
static WORD make(void)
{
    WORD d, event, end;
    MSSET *s;

    event = haveNext ? until(next.ms) : NEVER;
    if (!stepNumber && first)
        d = event < GAP ? event : 0;
    else {
        d = stepLeft;
        if (event < d + GAP)
            d = event;
        end = until(songLength);
        if (end < d)
            d = end;
        if (d < GAP)
            d = GAP;
        if (event > d && event - d < GAP)
            d = event;
    }
    /* 3579545 cycles in 3000 ms are 1193 + 109/600 each */
    cycleRest += d * 109U;
    _asm {
        mov ax, cycleRest
        xor dx, dx
        mov bx, 600
        div bx
        mov cycleRest, dx
        mov cx, ax
        mov ax, 1193
        mul d
        add ax, cx
        adc dx, 0
        add word ptr cycles, ax
        adc word ptr cycles + 2, dx
    }
    when += d;
    silentFor += d;
    while (d >= stepLeft) {
        ++stepNumber;
        stepLeft += STEP;
    }
    stepLeft -= d;

    MSRender(stepNumber);
    if (haveNext && next.ms <= when) {
        do {
            MSApply(stepNumber, next.status, next.data1, next.data2);
            if (fetch())
                return 1;
        } while (haveNext && next.ms <= when);
        MSRender(stepNumber);
    }

    if (!haveNext && when >= songLength)
        sealed = 1;
    else if (!msNews && msSet[0].voice[3].volume == 15 && silentFor < ALIVE)
        return 0;               /* the noise starts anew with every state */
    msNews = 0;
    silentFor = 0;
    pending = 1;
    /* The first state is always due at once. With a first event at 1 to 7 ms
       the clock would set out too late and find two states due. */
    if (first && when > GAP)
        origin = cycles;
    pair.frame.at = first ? 0UL : cycles - origin;
    first = 0;
    s = &msSet[0];
    pair.frame.p[0] = s->voice[0].p;
    pair.frame.p[1] = s->voice[1].p;
    pair.frame.p[2] = s->voice[2].p;
    pair.frame.noise = msNoise;
    pair.frame.mask = 15;
    pair.frame.volume = pair.fallbackVolume = 65535U;
    pair.pitDivisor = pair.flags = 0;
    if (!sealed) {
        pair.frame.volume = volumes(s);
        pair.pitDivisor = s->speakerDivisor;
        if (s->speakerFallback)
            pair.flags = TCXP_FORCE_FOLD;
        pair.fallbackVolume = volumes(s + 1);
    }
    ++s;
    pair.fallbackP[0] = s->voice[0].p;
    pair.fallbackP[1] = s->voice[1].p;
    pair.fallbackP[2] = s->voice[2].p;
    return 0;
}

/* Hand on states until the music is ready up to a time. */
static WORD fill(DWORD ready)
{
    WORD r = 0;

    SongLock();
    while (pending || (!sealed && when < ready)) {
        if (!pending) {
            r = make();
            if (r)
                break;
            if (!pending)
                continue;
        }
        r = paired ? rpairput(&pair) : rput(&pair.frame);
        if (r) {
            r = r == 2 ? 0 : 1;         /* the clock has enough */
            break;
        }
        pending = 0;
        if (sealed) {
            r = rend();
            break;
        }
    }
    SongUnlock();
    return r;
}

/* ---- transport ---- */
WORD SongBank(WORD number)
{
    if (number > MS_BANK_REFERENCE)
        return 1;
    bank = number;
    MSBank(number);
    return 0;
}

WORD SongStop(void)
{
    if (opened && rclose())
        return 1;
    opened = 0;
    if (raw)
        FreeLibrary(raw);
    raw = 0;
    return 0;
}

WORD SongStart(void)
{
    WORD r;

    if (SongStop())
        return 1;
    if (load() || ropen()) {
        SongStop();
        return 1;
    }
    opened = 1;
    paired = pairMode();
    MSReset(paired ? 2 : 1, paired ? MS_SPEAKER : MS_FOLD);
    MSBank(bank);
    MSFlags(LTP_ENVELOPES);
    paused = failedWith = pumps = gaps = pending = sealed = 0;
    first = 1;
    when = cycles = origin = 0;
    songPlayed = lastPosition = lastClock = fraction = 0;
    stepNumber = cycleRest = silentFor = 0;
    stepLeft = STEP;
    songLength = smf_duration_ms();
    SongLock();
    r = !smf_rewind() || fetch();
    SongUnlock();
    if (r || fill(HEAD_START) || rstart()) {
        SongStop();
        return 1;
    }
    return 0;
}

/* Windows was too busy for too long, and the clock has played all it had and
   fallen silent. Go on from here: a gap is better than the end. */
static WORD goOn(void)
{
    if (rflush())
        return 1;
    if (pending) {
        origin += pair.frame.at;
        pair.frame.at = 0;
    } else
        first = 1;
    msNews = 1;
    songPlayed = lastPosition = when;
    lastClock = fraction = 0;
    ++gaps;
    return fill(when + HEAD_START) || rrearm();
}

WORD SongPump(void)
{
    DWORD played;
    WORD status;

    if (!opened)
        return 0;
    ++pumps;
    if (paused)
        return 1;
    update();
    if (songPlayed > songLength)
        songPlayed = songLength;
    status = rd(6);
    if (status == RAN_DRY && (pending || !sealed))
        status = goOn();
    if (status) {
        failedWith = status;
        return 2;
    }
    if (rd(7)) {
        songPlayed = songLength;
        return 0;
    }
    if (paired) {
        status = rstatus();
        if ((status == TCX_BUSY || status == TCX_UNAVAILABLE) && rsetbass(1))
            return 2;
    }
    /* DOS and full-screen programs stop the clock; go on after them. */
    if (rd(1) && !rd(20) && rresume())
        return 2;
    played = songPlayed - lastPosition;
    lastPosition = songPlayed;
    if (when < songPlayed + LOW && fill(songPlayed + LOW))
        return 2;
    if (when > songPlayed + PLENTY) {
        played += (played >> 2) + 10U;          /* a little more than was played */
        return fill(when + (played < MOST ? played : MOST)) ? 2 : 1;
    }
    /* Windows can be busy with itself for many seconds: build up a reserve,
       but give everybody else a turn after two clock ticks. */
    played = GetTickCount();
    do {
        if (fill(when + SLICE))
            return 2;
    } while (!sealed && !pending && when < songPlayed + PLENTY && GetTickCount() - played < 110UL);
    return 1;
}

/* Nobody needs the computer right now: a little more reserve. 0 is enough. */
WORD SongMore(void)
{
    if (!opened || paused || (sealed && !pending) || when > songPlayed + ENOUGH || rd(6))
        return 0;
    return !fill(when + SLICE) && !pending;
}

WORD SongRest(void)
{
    if (sealed || pending)      /* all done, or the clock is full */
        return 150;
    return when > songPlayed + PLENTY ? 150 : when > songPlayed + LOW ? 50 : 0;
}

DWORD SongPosition(void)
{
    if (opened && !paused) {
        update();
        if (songPlayed > songLength)
            songPlayed = songLength;
    }
    return songPlayed;
}

WORD SongPause(void)
{
    if (!opened || paused)
        return 1;
    update();
    if (rpause())
        return 1;
    paused = 1;
    return 0;
}

WORD SongResume(void)
{
    if (!opened || !paused || runpause())
        return 1;
    paused = 0;
    return 0;
}

WORD SongDebug(WORD what)
{
    switch (what) {
    case 0: return paused;
    case 1: return pumps;
    case 2: return gaps;
    case 3: return failedWith;
    case 4: return opened;
    case 6: return opened ? rd(2) : 0;  /* states played */
    case 7: return opened ? rd(0) : 0;  /* states waiting */
    }
    return 0;
}
