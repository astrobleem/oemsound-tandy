/* SPDX-License-Identifier: MIT
   Windows, SOUND.DRV and the interrupt broker as small stand-ins, so that the
   real driver runs as a DOS program. Time is a counter that the main program
   moves on. windows.h is not used here: its prototypes would be in the way. */
#include <dos.h>
#include <string.h>
#define FAR _far
#define PASCAL _pascal
typedef unsigned short WORD;
typedef unsigned long DWORD;
typedef long LONG;
typedef unsigned char BYTE;
typedef char FAR *LPSTR;
typedef int (FAR PASCAL *FARPROC)();
#define LOWORD(x) ((WORD)(DWORD)(x))
#define HIWORD(x) ((WORD)((DWORD)(x) >> 16))
#define MAKELONG(a, b) ((LONG)((WORD)(a) | ((DWORD)(WORD)(b) << 16)))
typedef int BOOL;
typedef WORD HANDLE;
typedef WORD HMODULE;
#include "TIMECLK.H"
#include "TCBURST.H"
#include "TCXBASS.H"

DWORD simCycles;                        /* now */
WORD simPeriod = 65535U;                /* until the next interrupt */
WORD simLatch = 65535U;                 /* and after that */
WORD simRunning;
WORD memory;                            /* 0 plenty, 1 none, 2 little */
WORD speakerTaken, unpaired;            /* another owner; an older clock */
WORD notices, notice;                   /* how often the player reported an end, and which */

/* ---- what the driver does to the sound ---- */
DWORD states, statesHash, chipBytes, chipHash;
WORD hashing;
int chipFile = -1;
static BYTE log[1022];
static WORD logged;

static void hash(DWORD *h, BYTE FAR *p, WORD n)
{
    DWORD x = *h;

    while (n--) {
        x ^= *p++;
        x = (x << 5) + (x >> 27) + (x << 1);
    }
    *h = x;
}

static WORD state(WORD r, void FAR *f, WORD n)
{
    if (!r) {
        ++states;
        if (hashing)
            hash(&statesHash, f, n);
    }
    return r;
}
WORD FAR PASCAL _loadds Push(TCFRAME FAR *f) { return state(TCPush(f), f, sizeof(*f)); }
WORD FAR PASCAL _loadds Live(TCFRAME FAR *f) { return state(TCLiveApply(f), f, sizeof(*f)); }
WORD FAR PASCAL _loadds PairPush(TCXPAIR FAR *f) { return state(TCXPairPush(f), f, sizeof(*f)); }
WORD FAR PASCAL _loadds PairLive(TCXPAIR FAR *f) { return state(TCXPairLive(f), f, sizeof(*f)); }

void chipFlush(void)
{
    unsigned n;

    if (chipFile >= 0 && logged)
        _dos_write(chipFile, (char far *)log, logged, &n);
    logged = 0;
}

/* time, 0 chip or 1 speaker, value */
static void chip(WORD value, BYTE kind)
{
    ++chipBytes;
    if (hashing) {
        hash(&chipHash, (BYTE FAR *)&simCycles, 4);
        hash(&chipHash, (BYTE FAR *)&value, 2);
    }
    if (chipFile < 0)
        return;
    if (logged == sizeof(log))
        chipFlush();
    *(DWORD *)(log + logged) = simCycles;
    log[logged + 4] = kind;
    *(WORD *)(log + logged + 5) = value;
    logged += 7;
}
void _cdecl PsgByte(WORD v) { chip(v & 255, 0); }

/* The byte is in al; every register stays as it is. */
void _cdecl hostByte(void)
{
    WORD v;

    _asm {
        push ax
        push bx
        push cx
        push dx
        push es
        mov byte ptr v, al
        mov byte ptr v + 1, 0
    }
    chip(v, 0);
    _asm {
        pop es
        pop dx
        pop cx
        pop bx
        pop ax
    }
}

static int FAR PASCAL _loadds PsgLease(unsigned version, unsigned what) { return 0; }
static int FAR PASCAL _loadds PitFast(WORD token, WORD divisor, WORD what)
{
    chip(what == TP_SET ? divisor : 0, 1);
    return 0;
}
static int FAR PASCAL _loadds PitLease(WORD version, TPINFO FAR *o, WORD n, WORD what)
{
    o->token = 0;
    if (speakerTaken && what == TP_CLAIM)
        return -3;
    o->size = sizeof(TPINFO);
    o->version = TP_VERSION;
    o->features = TP_FIXED | TP_EXCLUSIVE | TP_SUSPEND_SAFE;
    o->minDivisor = TP_MIN_DIVISOR;
    o->maxDivisor = TP_MAX_DIVISOR;
    o->token = 1;
    o->fast = PitFast;
    return 0;
}
int FAR PASCAL OpenSound(void) { return 1; }
void FAR PASCAL CloseSound(void) {}
int FAR PASCAL StopSound(void) { return 0; }

/* ---- the broker; a new period counts from the end of the running one ---- */
WORD _cdecl SaveIRQ(void)
{
    WORD f;

    _asm {
        pushf
        pop f
        cli
    }
    return f;
}
void _cdecl RestoreIRQ(WORD f)
{
    _asm {
        push f
        popf
    }
}
DWORD _cdecl ReadStamp(void) { return 0; }
DWORD _cdecl HiRead(void) { return simCycles; }
WORD _cdecl HiInstall(WORD s) { simRunning = 1; return 0; }
WORD _cdecl HiStop(void) { simRunning = 0; return 0; }
WORD _cdecl HiStatus(void) { return simRunning; }
WORD _cdecl HiMetric(WORD i) { return i == 9 ? simRunning : 1; }
WORD _cdecl HiRestart(void) { simRunning = 1; return 0; }
WORD _cdecl HiDetach(void) { return 0; }
WORD _cdecl HiPeriod(void) { return simPeriod; }
void _cdecl HiPrepare(WORD p) { simPeriod = simLatch = p; }
void _cdecl HiProgram(WORD p) { simLatch = p; }
void _cdecl HiAudio(WORD on) {}
void FAR PASCAL TimerEntry(void) {}
void FAR PASCAL NullEntry(void) {}
WORD FAR PASCAL CreateSystemTimer(WORD p, FARPROC f) { return 1; }
void FAR PASCAL KillSystemTimer(WORD t) {}

/* ---- modules ---- */
extern int FAR PASCAL MDOpen(), FAR PASCAL MDPush(), FAR PASCAL MDCommit(), FAR PASCAL MDStart(), FAR PASCAL MDPump();
extern int FAR PASCAL MDPause(), FAR PASCAL MDResume(), FAR PASCAL MDReset(), FAR PASCAL MDClose(), FAR PASCAL MDStatus();
extern int FAR PASCAL MDTiming(), FAR PASCAL MDInstrumentBank();
enum { RAW = 101, MIDI, MCI, SOUND, SYSTEM };
static struct {HANDLE module; char *name;} modules[] = {{RAW, "RAWCLK"}, {MIDI, "MIDICLK"}, {MCI, "MCITNDY"},
    {SOUND, "SOUND"}, {SYSTEM, "SYSTEM"}};
#define F (FARPROC)
static struct {HANDLE module; WORD number; FARPROC f;} exports[] = {
    {RAW, 1, F TCOpen}, {RAW, 2, F Push}, {RAW, 3, F TCStart}, {RAW, 4, F TCEnd}, {RAW, 5, F TCClose}, {RAW, 6, F TCDebug},
    {RAW, 11, F TCResume}, {RAW, 12, F TCClock}, {RAW, 13, F TCWideOpen}, {RAW, 14, F TCPause}, {RAW, 15, F TCUnpause},
    {RAW, 16, F TCFlush}, {RAW, 17, F TCRearm}, {RAW, 18, F TCMask}, {RAW, 19, F Live}, {RAW, 27, F TCXSetBass},
    {RAW, 28, F TCXStatus}, {RAW, 29, F TCXFrameMode}, {RAW, 34, F TCXPairCaps}, {RAW, 35, F PairPush}, {RAW, 36, F PairLive},
    {MIDI, 1, F MDOpen}, {MIDI, 2, F MDPush}, {MIDI, 3, F MDCommit}, {MIDI, 4, F MDStart}, {MIDI, 5, F MDPump},
    {MIDI, 6, F MDPause}, {MIDI, 7, F MDResume}, {MIDI, 8, F MDReset}, {MIDI, 9, F MDClose}, {MIDI, 10, F MDStatus},
    {MIDI, 13, F MDTiming}, {MIDI, 19, F MDInstrumentBank}, {SYSTEM, 2, F NullEntry}, {0, 0, 0}};

HANDLE FAR PASCAL GetModuleHandle(LPSTR s)
{
    char name[16];
    int i, start = 0;

    for (i = 0; s[i]; ++i)
        if (s[i] == '\\')
            start = i + 1;
    for (i = 0; i < 15 && s[start + i] && s[start + i] != '.'; ++i)
        name[i] = s[start + i];
    name[i] = 0;
    for (i = 0; i < 5; ++i)
        if (!strcmp(name, modules[i].name))
            return modules[i].module;
    return 0;
}
int FAR PASCAL GetModuleFileName(HANDLE h, LPSTR out, int n)
{
    static char path[] = "C:\\B\\MCITNDY.DLL";
    int i;

    for (i = 0; path[i]; ++i)
        out[i] = path[i];
    out[i] = 0;
    return i;
}
HANDLE FAR PASCAL LoadLibrary(LPSTR s) { HANDLE h = GetModuleHandle(s); return h ? h : 2; }
void FAR PASCAL FreeLibrary(HANDLE h) {}
FARPROC FAR PASCAL GetProcAddress(HANDLE h, LPSTR name)
{
    int i;

    if (h == SOUND)
        return name[5] == 'P' && name[6] == 'S' ? F PsgLease : F PitLease;
    if (h == RAW && unpaired && LOWORD(name) == 34)
        return 0;
    for (i = 0; exports[i].module; ++i)
        if (exports[i].module == h && !HIWORD(name) && exports[i].number == LOWORD(name))
            return exports[i].f;
    return 0;
}

/* ---- KERNEL ---- */
LPSTR FAR PASCAL lstrcpy(LPSTR d, LPSTR s)
{
    LPSTR r = d;

    while ((*d++ = *s++) != 0)
        ;
    return r;
}
HANDLE FAR PASCAL GetCurrentTask(void) { return 7; }
DWORD FAR PASCAL GetWinFlags(void) { return 0; }
void FAR PASCAL Yield(void) {}
DWORD FAR PASCAL GetTickCount(void) { return (simCycles >> 16) * 55UL; }
DWORD FAR PASCAL GetFreeSpace(WORD f) { return memory == 2 ? 20000UL : 500000UL; }
HANDLE FAR PASCAL GlobalAlloc(WORD f, DWORD n)
{
    unsigned s;

    return memory == 1 || _dos_allocmem((unsigned)((n + 15) >> 4), &s) ? 0 : s;
}
HANDLE FAR PASCAL GlobalReAlloc(HANDLE h, DWORD n, WORD f)
{
    unsigned most;

    _dos_setblock((unsigned)((n + 15) >> 4), h, &most);
    return h;
}
LPSTR FAR PASCAL GlobalLock(HANDLE h) { return (LPSTR)((DWORD)h << 16); }
BOOL FAR PASCAL GlobalUnlock(HANDLE h) { return 0; }
HANDLE FAR PASCAL GlobalFree(HANDLE h) { _dos_freemem(h); return 0; }
int FAR PASCAL _lopen(LPSTR name, int mode)
{
    int h;

    return _dos_open((char *)LOWORD(name), mode & 0x70, &h) ? -1 : h;
}
int FAR PASCAL _lclose(int h) { return _dos_close(h); }
int FAR PASCAL _lread(int h, LPSTR p, int n)
{
    unsigned got;

    return _dos_read(h, p, n, &got) ? -1 : (int)got;
}
LONG FAR PASCAL _llseek(int h, LONG to, int from)
{
    WORD lower = LOWORD(to), upper = HIWORD(to), failed;

    _asm {
        mov ah, 42h
        mov al, byte ptr from
        mov bx, h
        mov cx, upper
        mov dx, lower
        int 21h
        sbb bx, bx
        mov failed, bx
        mov lower, ax
        mov upper, dx
    }
    return failed ? -1L : MAKELONG(lower, upper);
}

/* ---- USER ---- */
WORD FAR PASCAL RegisterClass(void FAR *c) { return 1; }
BOOL FAR PASCAL UnregisterClass(LPSTR n, HANDLE h) { return 1; }
HANDLE FAR PASCAL CreateWindow(LPSTR c, LPSTR t, DWORD s, int x, int y, int w, int h, HANDLE p, HANDLE m, HANDLE i, LPSTR d) { return 9; }
BOOL FAR PASCAL DestroyWindow(HANDLE w) { return 1; }
WORD FAR PASCAL SetTimer(HANDLE w, int i, WORD t, FARPROC f) { return 1; }
BOOL FAR PASCAL KillTimer(HANDLE w, int i) { return 1; }
BOOL FAR PASCAL IsWindow(HANDLE w) { return 1; }
HANDLE FAR PASCAL GetWindowTask(HANDLE w) { return 7; }
BOOL FAR PASCAL PostMessage(HANDLE w, WORD m, WORD a, LONG b)
{
    if (m == 0x3b9) {
        ++notices;
        notice = a;
    }
    return 1;
}
LONG FAR PASCAL DefWindowProc(HANDLE w, WORD m, WORD a, LONG b) { return 0; }
