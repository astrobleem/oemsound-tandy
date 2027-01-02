/* SPDX-License-Identifier: MIT
   Copyright (c) 2026 OpenAI, for the published driver this comes from;
   Copyright (c) 2026 Windows XT contributors, for the changes.
   MCITNDY.DLL of the Studio kit: opens, plays and pauses one MIDI file for the
   program that called it. Commands and answers are those of
   experimental/WINLIB30/SOURCE/MCITNDY.C. */
#define WINVER 0x0300
#define MCI_IMPL
#include <windows.h>
#include "MCIAPI.H"
#include "SMF.H"
#include "SONG.H"
#include "MIDISKIP.H"

#define SPARE 32768UL           /* leave this much memory to everybody else */
#define PIECE 16384U            /* bytes to read at a time */
#define WINDOW 512U             /* and of each track of a song that does not fit */

static char className[] = "MCITNDYService";
static HTASK owner, opening;
static HWND service, notify;
static WORD device, serial = 1, playing, paused, inPump;
static WORD count, fileBytes, openStage, refillCalls, maxPumpMs;
static DWORD length, position, lastPump;
static HMODULE pin;
static HFILE hfile = -1;
static HANDLE song;             /* memory for the song, or 0 */
static WORD whole;              /* it holds the whole file */
static LPSTR songAt;

static int valid(WORD id)
{
    return device && id == device && owner == GetCurrentTask();
}

static void signal(WORD reason)
{
    HWND w = notify;

    notify = 0;
    if (w && IsWindow(w))
        PostMessage(w, MC_NOTIFYMSG, reason, (LONG)device);
}

/* ---- the file ---- */
static LPSTR songByte(DWORD at)
{
    return (LPSTR)MAKELONG(LOWORD((DWORD)songAt) + ((WORD)at & 15),
        HIWORD((DWORD)songAt) + (WORD)(at >> 4));
}

void SongLock(void)
{
    if (song) {
        songAt = GlobalLock(song);
        smf_memory((unsigned char far *)songAt);
    }
}

void SongUnlock(void)
{
    if (song)
        GlobalUnlock(song);
}

static void closeFile(void)
{
    if (hfile >= 0)
        _lclose(hfile);
    hfile = -1;
}

static void freeFile(void)
{
    smf_close();
    closeFile();
    if (song)
        GlobalFree(song);
    song = whole = 0;
    count = 0;
}

static unsigned readAt(DWORD at, unsigned char far *dst, unsigned n)
{
    LPSTR p;
    unsigned i;

    if (whole) {
        p = songByte(at);
        for (i = 0; i < n; ++i)
            dst[i] = p[i];
        return n;
    }
    if (hfile < 0 || _llseek(hfile, (LONG)at, 0) < 0)
        return 0;
    return _lread(hfile, (LPSTR)dst, n) == n ? n : 0;
}

/* Take the song into memory that is free anyway: nobody's code is thrown out
   for it, and nothing is moved unless there is no other way. */
static WORD room(DWORD size, DWORD spare)
{
    if (GetFreeSpace(0) < size + spare)
        return 0;               /* asking in vain takes half a second */
    song = GlobalAlloc(GMEM_MOVEABLE | GMEM_NOCOMPACT, size + spare);
    if (!song)
        song = GlobalAlloc(GMEM_MOVEABLE | GMEM_NODISCARD, size + spare);
    if (!song)
        return 0;
    GlobalReAlloc(song, size, GMEM_MOVEABLE | GMEM_NODISCARD);
    songAt = GlobalLock(song);
    if (!songAt) {
        GlobalFree(song);
        song = 0;
    }
    return song != 0;
}

/* The whole song if possible, else room for a piece of every track. */
static void keepSong(DWORD size)
{
    DWORD at;
    WORD n;

    if (!room(size + 16UL, SPARE)) {
        room((DWORD)WINDOW * SMF_MAX_TRACKS, SPARE / 4);
        return;
    }
    if (!_llseek(hfile, 0L, 0)) {
        for (at = 0; at < size; at += n) {
            n = size - at > (DWORD)PIECE ? PIECE : (WORD)(size - at);
            if (_lread(hfile, songByte(at), n) != n)
                break;
        }
        if (at == size) {
            closeFile();
            whole = 1;
            return;
        }
    }
    GlobalUnlock(song);
    GlobalFree(song);
    song = 0;
}

static WORD admissionGroup;
static DWORD admissionAt, admissionResult;
static int admitEvent(const SMF_EVENT *e)
{
    DWORD msg;

    if (e->ms != admissionAt) {
        admissionAt = e->ms;
        admissionGroup = 0;
    }
    msg = MAKELONG(e->status | (e->data1 << 8), e->data2);
    if (MSSkipMessage(msg))
        return 1;
    if (++admissionGroup > 1024) {
        admissionResult = MC_BADFILE;
        return 0;
    }
    if (!MSValidMessage(msg, 1)) {
        admissionResult = MC_UNSUPPORTED;
        return 0;
    }
    return 1;
}

static DWORD readFile(LPCSTR name)
{
    LONG size;
    int r;

    hfile = _lopen(name, OF_READ | OF_SHARE_DENY_WRITE);
    if (hfile < 0)
        return MC_BADFILE;
    size = _llseek(hfile, 0L, 2);
    if (size <= 0L)
        return MC_BADFILE;
    if (size <= (LONG)SMF_MAX_FILE)
        keepSong((DWORD)size);
    admissionGroup = 0;
    admissionAt = 0xffffffffUL;
    admissionResult = 0;
    r = smf_open(readAt, song ? (unsigned char far *)songAt : 0, whole ? 0 : WINDOW, (DWORD)size, admitEvent);
    SongUnlock();
    if (r != 1)
        return r == SMF_OPEN_REJECTED ? admissionResult : MC_BADFILE;
    length = smf_duration_ms();
    count = smf_event_count();
    if (!count)
        return MC_BADFILE;
    fileBytes = size > 65535L ? 65535U : (WORD)size;
    return 0L;
}

/* ---- service ---- */
WORD MCEXPORT MciPump(void)
{
    WORD r;
    DWORD then, span;

    if (!valid(device) || !playing || inPump)
        return 0;
    then = GetTickCount();
    /* The program's timer, ours and every question for the position end up
       here. With a reserve in hand every third clock tick is enough. */
    if (then - lastPump < (DWORD)SongRest())
        return 0;
    lastPump = then;
    inPump = 1;
    r = SongPump();
    position = songPlayed;
    ++refillCalls;
    if (r != 1 && !SongStop()) {
        playing = paused = 0;
        signal(r ? MC_FAILURE : MC_SUCCESS);
    }
    span = GetTickCount() - then;
    if (span > maxPumpMs)
        maxPumpMs = span > 65535UL ? 65535U : (WORD)span;
    inPump = 0;
    return 0;
}

/* For the message loop of a program that has nothing to do: adds a little to
   the reserve and returns 0 when there is enough. */
WORD MCEXPORT MciIdle(void)
{
    WORD more;

    if (!valid(device) || !playing || paused || inPump)
        return 0;
    inPump = 1;
    more = SongMore();
    inPump = 0;
    return more;
}

LONG MCEXPORT MciWnd(HWND w, WORD m, WORD a, LONG b)
{
    if (m == WM_TIMER) {
        MciPump();
        return 0L;
    }
    if ((m == WM_CLOSE || (m == WM_ENDSESSION && a)) && valid(device))
        MciCommand(device, MC_CLOSE, 0L, 0L);
    return DefWindowProc(w, m, a, b);
}

static DWORD openSong(MCOPEN FAR *p)
{
    static WNDCLASS cls;
    static char name[144];
    HMODULE h;
    DWORD result;

    opening = GetCurrentTask();
    openStage = 1;
    result = readFile(p->element);
    if (result) {
        freeFile();
        opening = 0;
        return result;
    }
    h = GetModuleHandle("MCITNDY");
    pin = GetModuleFileName(h, name, sizeof(name)) ? LoadLibrary(name) : 0;
    if (pin < 32) {
        pin = 0;
        freeFile();
        opening = 0;
        return MC_BUSY;
    }
    cls.lpfnWndProc = MciWnd;
    cls.hInstance = h;
    cls.lpszClassName = className;
    RegisterClass(&cls);
    service = CreateWindow(className, "", 0, 0, 0, 1, 1, 0, 0, h, 0L);
    /* For programs that never call MciPump themselves; three times as often
       only costs time, as the reserve lasts for seconds. */
    if (!service || !SetTimer(service, 1, 165, 0)) {
        if (service)
            DestroyWindow(service);
        service = 0;
        UnregisterClass(className, h);
        h = pin;
        pin = 0;
        freeFile();
        opening = 0;
        FreeLibrary(h);
        return MC_BUSY;
    }
    owner = opening;
    device = serial++;
    if (!serial)
        serial = 1;
    position = 0;
    playing = paused = notify = 0;
    SongBank(0);
    p->device = device;
    opening = openStage = 0;
    return 0;
}

static DWORD answer(MCSTATUS FAR *st)
{
    MciPump();
    switch (st->item) {
    case MC_LENGTH:
        st->result = length;
        break;
    case MC_POSITION:
        st->result = position;
        break;
    case MC_MODE:
        st->result = paused ? MC_PAUSED : playing ? MC_PLAYING : MC_STOPPED;
        break;
    case MC_FORMAT:
        st->result = 0;
        break;
    case MC_READY:
        st->result = 1;
        break;
    default:
        return MC_UNSUPPORTED;
    }
    return 0;
}

static DWORD play(DWORD flags, MCGEN FAR *p)
{
    HWND w = 0;

    if (flags & ~MC_NOTIFY)
        return MC_FLAGS;
    if (flags & MC_NOTIFY) {
        if (!p)
            return MC_PARAM;
        w = (HWND)p->callback;
        if (!IsWindow(w) || GetWindowTask(w) != owner)
            return MC_PARAM;
    }
    if (playing || SongStart())
        return MC_BUSY;
    playing = 1;
    paused = 0;
    position = 0;
    refillCalls = maxPumpMs = 0;
    lastPump = GetTickCount();
    notify = w;
    return 0;
}

DWORD MCEXPORT MciCommand(WORD id, WORD message, DWORD flags, DWORD params)
{
    MCOPEN FAR *p;
    HMODULE h;

    if (message == MC_OPEN) {
        if (device || opening)
            return MC_BUSY;
        if (id)
            return MC_BADID;
        if (flags != (MC_ELEMENT | MC_TYPE | MC_TYPEID))
            return MC_FLAGS;
        if (!params)
            return MC_PARAM;
        p = (MCOPEN FAR *)params;
        if (p->type != (LPCSTR)523UL || !p->element)
            return MC_UNSUPPORTED;
        return openSong(p);
    }
    if (!valid(id))
        return MC_BADID;
    switch (message) {
    case MC_STATUS:
        if (flags != MC_ITEM)
            return MC_FLAGS;
        return params ? answer((MCSTATUS FAR *)params) : MC_PARAM;
    case MC_SET:
        if (flags != MC_TIME)
            return MC_FLAGS;
        if (!params)
            return MC_PARAM;
        return ((MCSET FAR *)params)->format ? MC_UNSUPPORTED : 0;
    case MC_PLAY:
        return play(flags, (MCGEN FAR *)params);
    case MC_PAUSE:
    case MC_RESUME:
        if (flags)
            return MC_FLAGS;
        if (!playing || (message == MC_PAUSE ? SongPause() : SongResume()))
            return MC_BUSY;
        paused = message == MC_PAUSE;
        position = SongPosition();
        return 0;
    case MC_STOP:
    case MC_CLOSE:
        if (flags)
            return MC_FLAGS;
        if (playing)
            position = SongPosition();
        if (SongStop())
            return MC_BUSY;
        playing = paused = 0;
        signal(MC_ABORTED);
        if (message == MC_CLOSE) {
            KillTimer(service, 1);
            DestroyWindow(service);
            service = 0;
            UnregisterClass(className, GetModuleHandle("MCITNDY"));
            freeFile();
            device = 0;
            owner = 0;
            h = pin;
            pin = 0;
            if (h)
                FreeLibrary(h);
        }
        return 0;
    }
    return MC_UNSUPPORTED;
}

DWORD MCEXPORT MciString(LPSTR cmd, LPSTR out, WORD size, HWND w)
{
    return MC_UNSUPPORTED;
}

WORD MCEXPORT MciError(DWORD error, LPSTR out, WORD size)
{
    static char text[] = "Bounded private MCI: operation refused";
    WORD i;

    if (!out || !size)
        return 0;
    for (i = 0; i + 1 < size && text[i]; ++i)
        out[i] = text[i];
    out[i] = 0;
    return 1;
}

WORD MCEXPORT MciBanks(void)
{
    return 4;
}

WORD MCEXPORT MciBank(WORD id, WORD bank)
{
    if (!valid(id))
        return (WORD)MC_BADID;
    if (bank > 3)
        return (WORD)MC_PARAM;
    return SongBank(bank) ? (WORD)MC_BUSY : 0;
}

WORD MCEXPORT MciDebug(WORD q)
{
    switch (q) {
    case 1: return count;
    case 2: return SongDebug(6);
    case 3: return refillCalls;
    case 4: return maxPumpMs;
    case 5: return 0;
    case 6: return fileBytes;
    case 7: return 1024;
    case 8: return SongDebug(3);
    case 9: return SongDebug(2);       /* gaps */
    case 10: return paused;
    }
    return openStage;
}

int MCEXPORT WEP(int reason)
{
    return 1;
}
