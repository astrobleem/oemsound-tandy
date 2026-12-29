/* SPDX-License-Identifier: MIT
   Copyright (c) 2026 OpenAI, for the published driver this comes from;
   Copyright (c) 2026 Windows XT contributors, for the changes.
   See SMF.H. Pointers handed on are near and point into the data segment of
   the DLL: whatever has its address taken is static. */
#include "SMF.H"

enum { CHANNEL = 1, TEMPO, OTHER, LAST };
#define NONE 255U

typedef struct {
    const unsigned char far *p;     /* next byte */
    unsigned left;                  /* bytes at p */
    SMF_ULONG at;                   /* file offset behind them */
    SMF_ULONG start, end;
    SMF_ULONG tick, tempo;
    unsigned char kind, running, code, d1, d2;
} TRACK;
static TRACK tracks[SMF_MAX_TRACKS];
static unsigned char window[SMF_MAX_TRACKS * SMF_WINDOW];
static int alone;                   /* one track at a time: it gets all pieces */
static unsigned char hdr[8];
static unsigned char far *mem;      /* the file, or a piece of every track */
static unsigned pieces;             /* bytes in each of them, 0 for the file */
static SMF_READ readFile;
static SMF_ULONG fileSize;
static unsigned trackCount, division, parsed, channels, fileChannels;
static int isOpen, hasFailed;
static const char *message = "No file open";

static SMF_ULONG nowTick, nowUs, nowMs, duration;
static unsigned nowRest;            /* us above nowMs */
static unsigned remainder;          /* part of a us, in 1/division */
static SMF_ULONG tempo, tempoWhole; /* us per beat, whole us per tick... */
static unsigned tempoPart;          /* ...and the rest in 1/division */

static TRACK *order[SMF_MAX_TRACKS + 1];    /* unfinished tracks by time, 0 ends */

static unsigned most, lately;       /* longest and latest run of events without a pause */

static int fail(const char *text)
{
    message = text;
    hasFailed = 1;
    return 0;
}

/* ---- bytes ---- */
static int refill(TRACK *t)
{
    SMF_ULONG n = t->end - t->at;
    unsigned most;
    unsigned char far *p;

    if (!n)
        return fail("Truncated track event");
    if (mem && !pieces) {
        if (n > 32768UL)
            n = 32768UL;
        t->p = (const unsigned char far *)
            ((((SMF_ULONG)mem & 0xffff0000UL) + ((t->at & 0xfffffff0UL) << 12)) |
             ((unsigned)(SMF_ULONG)mem + ((unsigned)t->at & 15U)));
    } else {
        p = mem ? mem : (unsigned char far *)window;
        most = mem ? pieces : SMF_WINDOW;
        if (alone)
            most *= SMF_MAX_TRACKS;
        else
            p += (t - tracks) * most;
        if (n > most)
            n = most;
        if (readFile(t->at, p, (unsigned)n) != (unsigned)n)
            return fail("MIDI file read error");
        t->p = p;
    }
    t->at += n;
    t->left = (unsigned)n;
    return 1;
}

#define MORE(t) (t->left || refill(t))
#define TAKE(t) (--t->left, *t->p++)
#define REST(t) (t->end - t->at + t->left)

static void skip(TRACK *t, SMF_ULONG n)
{
    if (n <= t->left) {
        t->left -= (unsigned)n;
        t->p += (unsigned)n;
    } else {
        t->at += n - t->left;
        t->left = 0;
    }
}

static int number(TRACK *t, SMF_ULONG *value)
{
    SMF_ULONG n = 0;
    unsigned i, b;

    for (i = 0; i < 4U; ++i) {
        if (!MORE(t))
            return 0;
        b = TAKE(t);
        n = (n << 7) | (b & 127U);
        if (!(b & 128U)) {
            *value = n;
            return 1;
        }
    }
    return fail("VLQ exceeds four bytes");
}

/* A meta or system event; the status byte b has been read. */
static int special(TRACK *t, unsigned b)
{
    static SMF_ULONG length;
    unsigned type = 0, i;

    t->running = 0;
    if (b == 255U) {
        if (!MORE(t))
            return 0;
        type = TAKE(t);
        if (type >= 128U)
            return fail("Invalid meta-event type");
    } else if (b != 240U && b != 247U)
        return fail("Unsupported system status in MIDI file");
    if (!number(t, &length))
        return 0;
    if (length > REST(t))
        return fail(b == 255U ? "Meta event exceeds track boundary" : "SysEx event exceeds track boundary");
    if (b == 255U && type == 47U) {
        if (length)
            return fail("End-of-track length is not zero");
        if (REST(t))
            return fail("Bytes follow end-of-track event");
        t->kind = LAST;
    } else if (b == 255U && type == 81U) {
        if (length != 3UL)
            return fail("Tempo event length is not three");
        t->tempo = 0;
        for (i = 0; i < 3U; ++i) {
            if (!MORE(t))
                return 0;
            t->tempo = (t->tempo << 8) | TAKE(t);
        }
        if (!t->tempo)
            return fail("Tempo must be nonzero");
        t->kind = TEMPO;
    } else
        skip(t, length);
    return 1;
}

/* The event at t if it is an ordinary one: up to two bytes of time, a channel
   message, everything in the buffer. 0 and nothing changed if it is not. */
static int quick(TRACK *t)
{
    int done = 0;

    if (t->left < 8U)
        return 0;
    _asm {
        mov di, t
        les si, [di].p
        mov cx, si
        xor ah, ah
        lods byte ptr es:[si]
        or al, al
        jns timed
        and al, 7fh
        mov ah, al
        lods byte ptr es:[si]
        or al, al
        js quit
        shl al, 1
        shr ax, 1
    timed:
        mov dx, ax
        lods byte ptr es:[si]
        mov bl, [di].running
        or al, al
        jns first
        cmp al, 0f0h
        jae quit
        mov bl, al
        lods byte ptr es:[si]
        or al, al
        js quit
    first:
        or bl, bl
        jz quit
        mov bh, al
        mov al, bl
        and al, 0e0h
        cmp al, 0c0h
        mov al, 0
        je one
        lods byte ptr es:[si]
        or al, al
        js quit
    one:
        add word ptr [di].tick, dx
        jc undo
        mov [di].d2, al
        mov [di].d1, bh
        mov [di].code, bl
        mov [di].running, bl
        mov [di].kind, 1
        mov word ptr [di].p, si
        sub cx, si
        add [di].left, cx
        mov done, 1
        jmp quit
    undo:
        sub word ptr [di].tick, dx
    quit:
    }
    return done;
}

/* Pass over all ordinary events at t without looking at them twice, in a loop
   that knows nothing but bytes: this is where opening a song spends its time. */
static int run(TRACK *t)
{
    unsigned at, stop, paragraph, ticks, status, n, start, tick, since, longest;

    if (t->left <= 16U)
        return 1;
    at = (unsigned)(SMF_ULONG)t->p;
    paragraph = (unsigned)((SMF_ULONG)t->p >> 16);
    stop = at + t->left - 12U;
    ticks = (unsigned)t->tick;
    status = t->running;
    if ((status & 0xe0) == 0xc0)
        status |= 256U;
    since = 0U - lately;
    longest = most;
    _asm {
        push ds
        mov si, at
        mov di, stop
        mov dx, ticks
        mov bx, status
        xor cx, cx
        mov ds, paragraph
        jmp next
    longer:
        mov longest, ax
        jmp noted
    later:
        and al, 7fh             /* two bytes of time */
        mov ah, al
        lodsb
        or al, al
        js slow
        shl al, 1
        shr ax, 1
        jmp moved
    fresh:
        cmp al, 0f0h            /* a new status */
        jae slow
        mov bl, al
        xor bh, bh
        and al, 0e0h
        cmp al, 0c0h
        jne two
        inc bh
    two:
        lodsb
        or al, al
        jns first
        jmp slow
    next:
        cmp si, di
        jae finish
        mov start, si
        mov tick, dx
        xor ah, ah
        lodsb
        or al, al
        jz same
        js later
    moved:
        add dx, ax
        jc slow
        mov ax, cx
        sub ax, since
        cmp ax, longest
        ja longer
    noted:
        mov since, cx
    same:
        lodsb
        or al, al
        js fresh
        or bl, bl
        jz slow
    first:
        or bh, bh
        jnz one
        lodsb
        or al, al
        js slow
    one:
        inc cx
        jmp next
    slow:
        mov si, start
        mov dx, tick
    finish:
        pop ds
        mov at, si
        mov ticks, dx
        mov status, bx
        mov n, cx
    }
    t->left -= at - (unsigned)(SMF_ULONG)t->p;
    t->p = (const unsigned char far *)(((SMF_ULONG)paragraph << 16) | at);
    t->tick = (t->tick & 0xffff0000UL) | ticks;
    if (n)
        t->running = (unsigned char)status;
    lately = n - since;
    most = lately > longest ? lately : longest;
    if (n > SMF_MAX_EVENTS - parsed)
        return fail("File exceeds event budget");
    parsed += n;
    channels += n;
    return 1;
}

/* Read the track's next event, which then waits for its turn. */
static int parse(TRACK *t)
{
    static SMF_ULONG delta;
    unsigned b;

    if (parsed >= SMF_MAX_EVENTS)
        return fail("File exceeds event budget");
    ++parsed;
    if (quick(t))
        return 1;
    if (!t->left && t->at >= t->end)
        return fail("Track lacks final end-of-track event");
    if (!MORE(t))
        return 0;
    b = TAKE(t);
    if (b & 128U) {
        --t->p;
        ++t->left;
        if (!number(t, &delta))
            return 0;
        t->tick += delta;
        if (t->tick < delta)
            return fail("Absolute tick overflow");
    } else if (b) {
        t->tick += b;
        if (t->tick < b)
            return fail("Absolute tick overflow");
    }
    if (!MORE(t))
        return 0;
    b = TAKE(t);
    t->kind = OTHER;
    if (b & 128U) {
        if (b >= 240U)
            return special(t, b);
        t->code = t->running = (unsigned char)b;
        if (!MORE(t))
            return 0;
        b = TAKE(t);
        if (b & 128U)
            return fail("Status byte where MIDI data was required");
    } else {
        if (!t->running)
            return fail("Running status without channel status");
        t->code = t->running;
    }
    t->d1 = (unsigned char)b;
    b = 0;
    if ((t->code & 0xe0) != 0xc0) {
        if (!MORE(t))
            return 0;
        b = TAKE(t);
        if (b & 128U)
            return fail("Status byte where MIDI data was required");
    }
    t->d2 = (unsigned char)b;
    t->kind = CHANNEL;
    return 1;
}

/* ---- time ---- */
static void setTempo(SMF_ULONG us)
{
    tempo = us;
    tempoWhole = us / division;
    tempoPart = (unsigned)(us % division);
}

/* Move on to a tick. n ticks are n * tempoWhole us and n * tempoPart parts,
   so nothing is ever rounded away, whatever the tempo does. */
static int moveTo(SMF_ULONG tick)
{
    SMF_ULONG n = tick - nowTick, us, a, b;
    int late = 0;

    if (!(n >> 16) && !(tempoWhole >> 16)) {
        _asm {
            mov bx, word ptr n
            mov ax, tempoPart
            mul bx
            add ax, remainder
            adc dx, 0
            div division
            mov remainder, dx
            mov cx, ax
            mov ax, word ptr tempoWhole
            mul bx
            add ax, cx
            adc dx, 0
            mov word ptr us, ax
            mov word ptr us + 2, dx
            add word ptr nowUs, ax
            adc word ptr nowUs + 2, dx
            adc late, 0
        }
    } else {
        a = n / division;
        b = n % division;
        us = SMF_MAX_US - nowUs;
        if (a > us / tempo)
            return fail("File exceeds one-hour duration budget");
        us -= a * tempo;
        n = b * tempoPart + remainder;
        b = b * tempoWhole + n / division;
        if (b > us)
            return fail("File exceeds one-hour duration budget");
        us = a * tempo + b;
        remainder = (unsigned)(n % division);
        nowUs += us;
    }
    if (late || nowUs > SMF_MAX_US || (nowUs == SMF_MAX_US && remainder))
        return fail("File exceeds one-hour duration budget");
    nowTick = tick;
    us += nowRest;
    if (us < 65536000UL) {
        _asm {
            mov ax, word ptr us
            mov dx, word ptr us + 2
            mov bx, 1000
            div bx
            mov nowRest, dx
            add word ptr nowMs, ax
            adc word ptr nowMs + 2, 0
        }
    } else {
        nowMs += us / 1000UL;
        nowRest = (unsigned)(us % 1000UL);
    }
    return 1;
}

/* ---- order ---- */
/* The first track has moved on: put it where it belongs now. Of events at the
   same time the one from the first track comes first. */
static void settle(void)
{
    _asm {
        mov di, offset order
        mov si, [di]
        mov ax, word ptr [si].tick
        mov dx, word ptr [si].tick + 2
    again:
        mov bx, [di + 2]
        or bx, bx
        jz here
        cmp dx, word ptr [bx].tick + 2
        jb here
        ja behind
        cmp ax, word ptr [bx].tick
        jb here
        ja behind
        cmp si, bx
        jb here
    behind:
        mov [di], bx
        inc di
        inc di
        jmp again
    here:
        mov [di], si
    }
}

int smf_next(SMF_EVENT *event)
{
    TRACK *t, **o;
    unsigned kind;

    if (!isOpen || hasFailed) {
        if (!hasFailed)
            fail("No file open");
        return -1;
    }
    for (;;) {
        t = order[0];
        if (!t)
            return 0;
        if (t->tick != nowTick && !moveTo(t->tick))
            return -1;
        kind = t->kind;
        if (kind == CHANNEL) {
            event->ms = nowMs;
            event->status = t->code;
            event->data1 = t->d1;
            event->data2 = t->d2;
        } else if (kind == TEMPO)
            setTempo(t->tempo);
        else if (kind == LAST) {
            for (o = order; (*o = o[1]) != 0; ++o)
                ;
            continue;
        }
        if (!parse(t))
            return -1;
        settle();
        if (kind == CHANNEL)
            return 1;
    }
}

static void startTime(void)
{
    nowTick = nowUs = nowMs = remainder = 0;
    nowRest = parsed = 0;
    setTempo(500000UL);
}

static void startTrack(TRACK *t)
{
    t->at = t->start;
    t->left = 0;
    t->tick = 0;
    t->running = 0;
}

int smf_rewind(void)
{
    TRACK *t;
    unsigned i;

    if (!isOpen)
        return fail("No file open");
    hasFailed = 0;
    message = "No error";
    startTime();
    order[0] = 0;
    /* Take the last track first: settle() puts each where it belongs. */
    for (i = trackCount; i--; ) {
        t = &tracks[i];
        startTrack(t);
        if (!parse(t))
            return 0;
    }
    for (i = trackCount; i--; ) {
        unsigned n = trackCount - i;

        for (; n; --n)
            order[n] = order[n - 1];
        order[0] = &tracks[i];
        settle();
    }
    return 1;
}

/* Check every track from its beginning to its end and add up the time. The
   tracks need not be merged for that as long as only one of them changes the
   tempo, and practically all songs are like that: 1 is done, -1 look closer. */
static int measure(void)
{
    TRACK *t, *conductor = 0;
    SMF_ULONG last = 0, before;
    unsigned crowd = 0;

    startTime();
    channels = 0;
    for (t = tracks; t < tracks + trackCount; ++t) {
        startTrack(t);
        most = lately = 0;
        for (;;) {
            if (!run(t))
                return 0;
            before = t->tick;
            if (!parse(t))
                return 0;
            if (t->kind == CHANNEL) {
                ++channels;
                lately = t->tick == before ? lately + 1U : 1U;
                if (lately > most)
                    most = lately;
            } else if (t->kind == TEMPO) {
                if (conductor && conductor != t)
                    return -1;
                conductor = t;
                if (t->tick != nowTick && !moveTo(t->tick))
                    return 0;
                setTempo(t->tempo);
            } else if (t->kind == LAST)
                break;
        }
        if (t->tick > last)
            last = t->tick;
        crowd += most;
    }
    if (last != nowTick && !moveTo(last))
        return 0;
    return crowd > 1000U ? -1 : 1;
}

void smf_memory(unsigned char far *memory)
{
    TRACK *t;

    if (!mem || memory == mem)
        return;
    mem = memory;
    for (t = tracks; t < tracks + trackCount; ++t)
        if (t->left) {
            t->at -= t->left;       /* fetch it again */
            t->left = 0;
        }
}

void smf_close(void)
{
    mem = 0;
    readFile = 0;
    fileSize = duration = 0;
    trackCount = division = fileChannels = 0;
    isOpen = hasFailed = 0;
    message = "No file open";
}

/* ---- opening ---- */
static int header(SMF_ULONG offset, unsigned n)
{
    if (readFile(offset, hdr, n) != n)
        return fail("MIDI file read error");
    return 1;
}
static unsigned word(unsigned i)
{
    return (hdr[i] << 8) | hdr[i + 1];
}
static SMF_ULONG chunkLength(void)
{
    return ((SMF_ULONG)word(4) << 16) | word(6);
}

int smf_open(SMF_READ read, unsigned char far *memory, unsigned piece, SMF_ULONG size, SMF_ADMIT admit)
{
    static SMF_EVENT event;
    unsigned format, declared;
    SMF_ULONG p, length;
    int status;

    smf_close();
    if (!read)
        return fail("Null MIDI read callback");
    if (size > SMF_MAX_FILE)
        return fail("MIDI file exceeds 1048576 bytes");
    if (size < 14U)
        return fail("Truncated MIDI header");
    readFile = read;
    mem = memory;
    pieces = piece;
    fileSize = size;
    if (!header(0, 8))
        return 0;
    if (word(0) != 0x4d54 || word(2) != 0x6864)     /* MThd */
        return fail("Missing MThd header");
    length = chunkLength();
    if (length < 6 || length > size - 8U)
        return fail("Invalid MIDI header length");
    if (!header(8, 6))
        return 0;
    format = word(0);
    declared = word(2);
    division = word(4);
    if (format > 1U)
        return fail("Only format 0 and format 1 are supported");
    if (!declared || declared > SMF_MAX_TRACKS || (!format && declared != 1U))
        return fail("Invalid or unsupported track count");
    if (!division || (division & 32768U))
        return fail("Only nonzero PPQN timing is supported");
    /* Less than a chunk header at the end is padding, unknown chunks are
       skipped. */
    for (p = length + 8U; p < size && size - p >= 8U; p += 8U + length) {
        if (!header(p, 8))
            return 0;
        length = chunkLength();
        if (length > size - p - 8U)
            return fail("MIDI chunk exceeds file boundary");
        if (word(0) == 0x4d54 && word(2) == 0x726b) {   /* MTrk */
            if (trackCount >= declared)
                return fail("More tracks than declared in header");
            tracks[trackCount].start = p + 8U;
            tracks[trackCount].end = p + 8U + length;
            ++trackCount;
        }
    }
    if (trackCount != declared)
        return fail("Fewer tracks than declared in header");
    alone = 1;
    status = measure();
    alone = 0;
    if (!status)
        return 0;
    isOpen = 1;
    if (status < 0) {
        /* The long way round: in the order of the performance. */
        channels = 0;
        status = smf_rewind() ? 1 : -1;
        while (status > 0) {
            status = smf_next(&event);
            if (status > 0) {
                ++channels;
                if (admit && !admit(&event)) {
                    isOpen = 0;
                    fail("Channel event rejected by admission callback");
                    return SMF_OPEN_REJECTED;
                }
            }
        }
        if (status < 0) {
            isOpen = 0;
            return 0;
        }
    }
    duration = nowMs;
    fileChannels = channels;
    if (!smf_rewind()) {
        isOpen = 0;
        return 0;
    }
    return 1;
}

const char *smf_error(void) { return message; }
SMF_ULONG smf_duration_ms(void) { return duration; }
unsigned smf_event_count(void) { return fileChannels; }
