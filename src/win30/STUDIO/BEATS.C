/* Tandy Beats Lab: a five-lane beat maker for Windows 3.0 in real mode on an 8088.
 *
 * The song engine (BEATPAT, BEATPLAY, FXCORE and FXMERGE) and the transport protocol are those of
 * src/win30/BEATLAB, unchanged. This file is the window: it draws with PANEL, one small piece at a
 * time, and never lets drawing keep the sound queue waiting.
 */
#define WINVER 0x0300
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <io.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include "BEATPAT.H"
#include "BEATPLAY.H"
#include "TIMECLK.H"
#include "TCBURST.H"
#include "TCXBASS.H"
#include "PANEL.H"
#include "BOX.H"
#include "FILEBOX.H"
#include "BEATS.RH"
#if BB_PREFILL != TCB_CAPACITY || (BB_PREFILL % BB_BATCH) != 0
#error Beats startup must fill the prepared transport queue in whole batches
#endif
#define TITLE "Tandy Beats Lab"
#define PULSE 1

/* ---- the transport, as in BEATLAB/BEATS.C --------------------------------- */
typedef WORD (FAR PASCAL *ZERO)(void);
typedef WORD (FAR PASCAL *ONE)(WORD);
typedef WORD (FAR PASCAL *REBASE)(DWORD);
typedef DWORD (FAR PASCAL *CLOCKFN)(void);
typedef WORD (FAR PASCAL *PUT)(TCBURST FAR *);
typedef WORD (FAR PASCAL *XPUT)(TCXBURST FAR *);
static ZERO openFn, startFn, closeFn, pauseFn, resumeFn, continueFn, endFn, statusFn;
static REBASE rebaseFn;
static ONE debug, xopenFn;
static CLOCKFN clockFn;
static PUT putFn;
static XPUT xputFn;

static HINSTANCE instance, module;
static HWND win, mmlEdit;
static BBPLAYER producer;
static BBBURST prepared;
static TCXBURST block;
static BPAT pat, before, sounding;              /* the song, one step back, and what plays */
static int opened, playing, paused, pending, ending, preparing, prepSettled, producerReady, servicing, oldClock, timerReady;
static unsigned usePit;
static DWORD lastDraw;
static int step = -1, lane, column, dirty, undoReady, mmlView, muted, drag = -1, dragOn, filled;
static int cursorShown = -1, cursorGone, named, demoNow, rebases, closing;
#ifdef SELFTEST
static int testing = 1;                         /* no questions, no dialogs */
#else
#define testing 0
#endif
static char appdir[144], file[144], name[32] = "Starter", status[64], mml[BP_MML_CAP];
static PNCTL list[72];
static int gx, gy, gw, gh, pw, ph;              /* the pads: origin, spacing, size */
static int sayX, sayY, sayW, sayH, sayWaits;
static BYTE plainNote[5] = {60, 64, 48, 42, 33};
static char *trouble = "Windows could not make the window. Close another program and try again.";
static char *noteName[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static char *demoFile[BP_DEMOS] = {"STARTER.BTS", "POCKET.BTS", "LOWRIDER.BTS", "FIVE.BTS", "NIGHT.BTS", "FXGROOVE.BTS"};

#define PAD(l, c) (400 + (l) * 8 + (c))
#define LED(c) (460 + (c))
#define TAG(l) (470 + (l))


static void say(char *s)
{
    if (!strcmp(status, s))
        return;
    strncpy(status, s, sizeof status - 1);
    sayWaits = 1;
}

static void markStep(int next)
{
    if (next == step)
        return;
    if (step >= 0) {
        PnSet(LED(step), NULL, S_DOT, K_SOFT, K_BACK);
        PnNow(LED(step));
    }
    step = next;
    if (step >= 0) {
        PnSet(LED(step), NULL, S_BAR, K_BACK, K_HOT);
        PnNow(LED(step));
    }
}

static void lamps(int n)                        /* the lamps fill up while the song is prepared */
{
    int i;
    for (i = 0; i < 8; i++)
        PnSet(LED(i), NULL, i < n ? S_BAR : S_DOT, i < n ? K_BACK : K_SOFT, i < n ? K_LIT : K_BACK);
}

static void transport(void)
{
    PnSet(IDM_PLAY, NULL, -1, playing || preparing ? K_BACK : K_LIT, playing || preparing ? K_LIT : K_BACK);
    PnSet(IDM_PAUSE, NULL, -1, paused ? K_BACK : K_WARN, paused ? K_WARN : K_BACK);
}

static int bindClock(void)
{
    char path[144];

    strcpy(path, appdir);
    strcat(path, "RAWCLK.DLL");
    module = LoadLibrary(path);
    if (module < 32) {
        module = 0;
        return 0;
    }
    openFn = (ZERO)GetProcAddress(module, (LPSTR)21L);
    putFn = (PUT)GetProcAddress(module, (LPSTR)22L);
    endFn = (ZERO)GetProcAddress(module, (LPSTR)23L);
    startFn = (ZERO)GetProcAddress(module, (LPSTR)3L);
    closeFn = (ZERO)GetProcAddress(module, (LPSTR)5L);
    debug = (ONE)GetProcAddress(module, (LPSTR)6L);
    pauseFn = (ZERO)GetProcAddress(module, (LPSTR)14L);
    resumeFn = (ZERO)GetProcAddress(module, (LPSTR)15L);
    continueFn = (ZERO)GetProcAddress(module, (LPSTR)11L);
    clockFn = (CLOCKFN)GetProcAddress(module, (LPSTR)12L);
    xopenFn = (ONE)GetProcAddress(module, (LPSTR)25L);
    xputFn = (XPUT)GetProcAddress(module, (LPSTR)26L);
    statusFn = (ZERO)GetProcAddress(module, (LPSTR)28L);
    rebaseFn = (REBASE)GetProcAddress(module, (LPSTR)37L);
    if (openFn && putFn && endFn && startFn && closeFn && debug && pauseFn && resumeFn && continueFn &&
        clockFn && xopenFn && xputFn && statusFn && rebaseFn)
        return 1;
    oldClock = !rebaseFn;
    FreeLibrary(module);
    module = 0;
    return 0;
}

/* The driver refuses to close while DOS or GDI is busy. Try a little, then again at every timer tick. */
static int stop(void)
{
    int tries = 0;

    preparing = prepSettled = 0;
    while (opened && closeFn())
        if (++tries == 40) {
            closing = 1;
            say("Stopping");
            return 0;
        }
    closing = 0;
    if (playing)
        markStep(-1);
    else if (step < 0)
        lamps(0);
    opened = playing = paused = pending = ending = 0;
    transport();
    say("Stopped");
    return 1;
}

static void fail(char *s)
{
    if (stop())
        say(s);
}

static void pauseSound(void)
{
    if (!playing)
        return;
    if ((paused ? resumeFn() : pauseFn()) != 0) {
        fail("Pause did not work: sound released");
        return;
    }
    paused = !paused;
    transport();
    say(paused ? "Paused" : "Playing");
}

/* The producer runs ahead of the audio clock. An empty queue falls silent in RAWCLK. */
static int pump(void)
{
    unsigned i, r, n = debug(0);

    if (n >= TCB_CAPACITY)
        return 1;
    n = TCB_CAPACITY - n;
    if (n > BB_BATCH)
        n = BB_BATCH;
    for (i = 0; i < n; ++i) {
        if (!pending) {
            if (!BBNext(&producer, &prepared)) {
                if (!ending) {
                    if (endFn())
                        return 0;
                    ending = 1;
                }
                return 1;
            }
            block.at = prepared.at;
            block.count = prepared.count;
            block.pitDivisor = prepared.pit;
            for (r = 0; r < block.count; ++r)
                block.data[r] = prepared.data[r];
            pending = 1;
        }
        r = usePit ? xputFn(&block) : putFn((TCBURST FAR *)&block);
        if (r == 2)
            return 1;
        if (r)
            return 0;
        pending = 0;
    }
    return 1;
}

static void play(void)
{
    int l;
    unsigned r;

    if (!stop())
        return;
    if (!timerReady || !module) {
        say(oldClock ? "Close older players, then restart Windows" : "RAWCLK.DLL is missing: copy the whole kit");
        return;
    }
    say("Getting the song ready");
    sounding = pat;
    for (l = 0; l < BP_LANES; l++)
        if (muted & (1 << l)) {
            memset(sounding.note[l], 0, BP_STEPS);
            memset(sounding.trigger[l], 0, BP_STEPS);
        }
    if (!(producerReady && BBRestart(&producer, &sounding))) {
        producerReady = 0;
        if (!BBPrepare(&producer, &sounding)) {
            say("This pattern cannot be played");
            return;
        }
        producerReady = 1;
    }
    usePit = sounding.pit;
    r = usePit ? xopenFn(1) : openFn();
    if (r) {
        say("Another program has the sound");
        return;
    }
    opened = 1;
    if (usePit && statusFn()) {
        fail("No speaker sound: start with GO from DOS");
        return;
    }
    pending = ending = prepSettled = filled = 0;
    preparing = 1;
    transport();
}

static void giveTime(void)
{
    Yield();
}

/* Preparation is foreground work in small batches with input between them. Stop, deactivation and
   closing cancel it before the clock starts. */
static void servicePreparation(void)
{
    int n;

    if (!preparing || servicing)
        return;
    servicing = 1;
    if (!pump()) {
        fail("Could not prepare the song");
        goto done;
    }
    n = debug(0) / (BB_PREFILL / 8);
    if (n != filled) {
        filled = n;
        lamps(n);
    }
    if (debug(0) < BB_PREFILL)
        goto done;
    if (!prepSettled) {                         /* let Windows finish its work with a full queue */
        prepSettled = 1;
        giveTime();
        goto done;
    }
    if (!preparing)
        goto done;
    if (!opened || !win || playing) {
        preparing = 0;
        goto done;
    }
    if (usePit && statusFn() != TCX_AVAILABLE) {
        fail("The speaker was taken by another program");
        goto done;
    }
    if (startFn()) {
        fail("No sound clock: start with GO from DOS");
        goto done;
    }
    lastDraw = 0;
    preparing = 0;
    playing = 1;
    lamps(0);
    markStep(0);
    say("Playing");
done:
    servicing = 0;
}

static void servicePlayback(void)
{
    DWORD cycles, shift, ticks;
    WORD r;

    if (servicing || closing || !opened || !playing || paused)
        return;
    servicing = 1;
    cycles = clockFn();
    if (debug(6)) {
        fail("Windows was too busy: sound released");
        goto done;
    }
    if (debug(7)) {
        stop();
        goto done;
    }
    if (debug(1) && !debug(20)) {
        if (debug(21)) {                        /* DOS or GDI is still finishing */
            giveTime();
            goto done;
        }
        r = continueFn();
        if (r && !debug(20)) {
            if (debug(21)) {
                giveTime();
                goto done;
            }
            fail("Could not resume: sound released");
            goto done;
        }
    }
    r = usePit ? statusFn() : TCX_AVAILABLE;
    if (r != TCX_AVAILABLE && r != TCX_SUSPENDED) {
        fail("The speaker was taken by another program");
        goto done;
    }
    ticks = testing && producer.song.tempo == 100 ? 144UL : BB_REBASE_TICKS;
    shift = BBStamp(ticks);
    if (cycles >= shift * 2UL) {
        if (producer.tick <= ticks || rebaseFn(shift) || !BBRebase(&producer, ticks)) {
            fail("Sound clock error");
            goto done;
        }
        if (pending) {
            prepared.at -= shift;
            block.at -= shift;
        }
        lastDraw = lastDraw >= shift ? lastDraw - shift : 0;
        cycles -= shift;
        ++rebases;
    }
    if (!pump()) {
        fail("Could not prepare the song");
        goto done;
    }
    cycles = clockFn();
    if (cycles - lastDraw >= 298295UL) {        /* 12 times a second is enough for the lamps */
        lastDraw = cycles;
        markStep(BBStep((cycles / 3579545UL) * 180UL + (cycles % 3579545UL) * 180UL / 3579545UL, producer.song.tempo));
    }
done:
    servicing = 0;
}

/* ---- what the pads and labels show ---------------------------------------- */

static void noteText(char *s, int l, int n, int fx)
{
    if (!n)
        *s = 0;
    else if (fx && n == 60)
        strcpy(s, "FX");
    else if (fx)
        wsprintf(s, "%s%d", (LPSTR)(n > 60 ? "+" : ""), n - 60);
    else if (l == 3)
        strcpy(s, n < 37 ? "KIK" : n == 38 || n == 40 ? "SNR" : n == 42 || n == 44 || n == 46 ? "HAT" : "TOM");
    else
        wsprintf(s, "%s%d", (LPSTR)noteName[n % 12], n / 12 - 1);
}

static void showPad(int l, int c)
{
    char s[8];
    int n = pat.note[l][c], off = muted & (1 << l);

    noteText(s, l, n, pat.trigger[l][c]);
    if (n)
        PnSet(PAD(l, c), s, S_PAD | S_FIXED, off ? K_SOFT : K_BACK, off ? K_BACK : pat.trigger[l][c] ? K_TEXT : K_L1 + l);
    else
        PnSet(PAD(l, c), "", S_DOT, K_SOFT, K_WELL);
}

static void showLane(int l)
{
    char *s = (char *)BPPreset(pat.program[l < 3 ? l : 0]);
    int off = (muted & (1 << l)) || (l == 4 && !pat.pit), c;

    if (l > 2)
        s = l == 3 ? "DRUMS" : "SPKR";
    if (pat.loaded[l])
        s = "FX";
    PnSet(TAG(l), s, (off ? S_KEY : S_PAD) | S_FIXED, off ? (pnColors >= 16 ? K_L1 + l : K_SOFT) : K_BACK, off ? K_BACK : K_L1 + l);
    for (c = 0; c < 8; c++)
        showPad(l, c);
}

static void showNote(void)
{
    char s[8];
    noteText(s, lane, pat.note[lane][column], pat.trigger[lane][column]);
    PnSet(IDC_NOTE, *s ? s : "-", -1, K_L1 + lane, -1);
}

static void showSong(void)
{
    char s[40];

    wsprintf(s, "%s%s", (LPSTR)name, (LPSTR)(dirty ? " *" : ""));
    PnSet(IDC_NAME, s, -1, -1, -1);
    wsprintf(s, "%u", pat.tempo);
    PnSet(IDC_TEMPO, s, -1, -1, -1);
    PnSet(IDM_SPEAKER, NULL, -1, pat.pit ? K_BACK : K_SOFT, pat.pit ? K_L5 : K_BACK);
}

static void showAll(void)
{
    int l;
    for (l = 0; l < 5; l++)
        showLane(l);
    showNote();
    showSong();
    if (mmlView && mmlEdit) {
        if (!BPMML(&pat, mml, sizeof mml))
            strcpy(mml, "Imported effects have no MML. Save the pattern as .BTS instead.");
        SetWindowText(mmlEdit, mml);
    }
}

/* the frame around the chosen pad lives in the gap between pads, so moving it redraws no pad */
static void cursor(void)
{
    int now = mmlView ? -1 : lane * 8 + column, c, k;
    HDC dc;

    if (now == cursorShown && !cursorGone)
        return;
    dc = GetDC(win);
    for (k = 0; k < 2; k++) {
        c = k ? now : cursorGone ? -1 : cursorShown;
        if (c >= 0 && (k || c != now))
            PnFrame(dc, gx + (c & 7) * gw - (gw - pw) / 2, gy + (c >> 3) * gh - 1, pw + (gw - pw) / 2 * 2, ph + 2, k ? K_TEXT : K_BACK);
    }
    ReleaseDC(win, dc);
    cursorShown = now;
    cursorGone = 0;
}

static void edited(void)
{
    if (!dirty) {
        dirty = 1;
        showSong();
    }
    if (playing || preparing)
        say("You will hear changes at the next Play");
}

static void keep(void)                          /* for Undo */
{
    before = pat;
    undoReady = 1;
}

static void go(int l, int c)
{
    lane = l;
    column = c;
    showNote();
}

static void put(int l, int c, int note, int fx)
{
    pat.note[l][c] = (BYTE)note;
    pat.trigger[l][c] = (BYTE)(note && fx);
    showPad(l, c);
    if (l == lane && c == column)
        showNote();
    edited();
}

static void toggle(int l, int c)
{
    keep();
    put(l, c, pat.note[l][c] ? 0 : pat.loaded[l] ? 60 : plainNote[l], pat.loaded[l] != 0);
}

/* On the drum lane the four drums follow each other; with Shift every number can be reached. */
static void pitch(int by)
{
    static BYTE drum[4] = {36, 38, 42, 45};
    int n = pat.note[lane][column], fx = pat.trigger[lane][column], i;
    int lo = lane == 3 ? 35 : lane == 4 ? BP_PIT_MIN : 45, hi = lane == 3 ? 81 : 96;

    keep();
    if (!n) {
        fx = pat.loaded[lane] != 0;
        n = fx ? 60 : plainNote[lane];
    } else if (lane == 3 && !fx && GetKeyState(VK_SHIFT) >= 0) {
        for (i = 0; i < 4 && (int)drum[i] < n; i++)
            ;
        i = by > 0 ? (i < 4 && (int)drum[i] == n ? i + 1 : i) : i - 1;
        n = drum[(i + 4) & 3];
    } else
        n += by * (GetKeyState(VK_CONTROL) < 0 ? 12 : 1);
    if (n < lo)
        n = lo;
    if (n > hi)
        n = hi;
    put(lane, column, n, fx);
}

static void tempo(int by)
{
    int n = (int)pat.tempo + by;
    keep();
    pat.tempo = n < 40 ? 40 : n > 240 ? 240 : n;
    showSong();
    edited();
}

static int ask(char *text, int type)
{
    int r = box(instance, win, text, TITLE, type);
    SetFocus(win);
    return r;
}

static int saveSong(int as);
static int mayLeave(void)                       /* 1: the song may be replaced */
{
    int r;
    if (!dirty || testing)
        return 1;
    r = ask("Save the changes to this pattern?", BOX_YESNOCANCEL);
    return r == IDNO || (r == IDYES && saveSong(0));
}

static char *leaf(char *path)
{
    char *s = strrchr(path, '\\');
    return s ? s + 1 : path;
}

static void setFile(char *leafName)
{
    strcpy(file, appdir);
    strcat(file, leafName);
}

static void demo(int n)
{
    if (!mayLeave() || !stop())
        return;
    strcpy(name, BPDemo(&pat, n));
    setFile(demoFile[n]);
    demoNow = n;
    dirty = undoReady = muted = 0;
    showAll();
    say(pat.pit ? "Demo with PC speaker bass. F5 plays" : "Demo loaded. F5 plays");
}

static void fileError(int r)
{
    say(r == BP_FORMAT ? "That is not a pattern: nothing changed" : r == BP_OPEN ? "Cannot open that file" :
        r == BP_EXISTS ? "A temporary file is in the way: use a new name" :
        r == BP_RECOVER ? "Not saved: the old pattern is in the .BAK file" : "Disk error: check space and write protection");
}

static int openSong(char *path)
{
    BPAT loaded;
    int r = BPLoad(&loaded, path);

    if (r) {
        fileError(r);
        return 0;
    }
    if (!stop())
        return 0;
    pat = loaded;
    strcpy(file, path);
    strcpy(name, leaf(path));
    dirty = undoReady = muted = 0;
    showAll();
    say("Opened");
    return 1;
}

static int saveSong(int as)
{
    char path[144];
    int r;

    strcpy(path, file);
    if ((as || !named) && !testing && !fileBox(instance, win, "Save pattern", "BTS", path, 1)) {
        SetFocus(win);
        return 0;
    }
    SetFocus(win);
    r = BPSave(&pat, path, 0);
    if (r == BP_EXISTS) {
        if (strcmp(path, file) && !testing &&
            ask("That name is in use. Replace it? The old pattern becomes a .BAK file.", BOX_YESNO) != IDYES)
            return 0;
        r = BPSave(&pat, path, 1);
    }
    if (r) {
        fileError(r);
        return 0;
    }
    strcpy(file, path);
    strcpy(name, leaf(path));
    dirty = 0;
    named = 1;
    showSong();
    say("Saved");
    return 1;
}

static int importFX(char *path)
{
    FXPATCH loaded;

    if (FXLoad(&loaded, path)) {
        say("That is not an effect: nothing changed");
        return 0;
    }
    if (!BPFits(&loaded, lane)) {
        say("Tones fit lanes 1-3, noise 4, speaker 5");
        return 0;
    }
    if (!stop())
        return 0;
    keep();
    pat.patch[lane] = loaded;
    pat.loaded[lane] = 1;
    memset(pat.fxName[lane], 0, 13);
    strcpy(pat.fxName[lane], leaf(path));
    if (lane == 4)
        pat.pit = 1;
    put(lane, column, 60, 1);
    showLane(lane);
    showSong();
    say("Effect imported: E switches note and effect");
    return 1;
}

static int exportMML(char *path)
{
    unsigned n = BPMML(&pat, mml, sizeof mml);
    int f, bad;

    if (!n) {
        say("Imported effects have no MML");
        return 0;
    }
    f = open(path, O_WRONLY | O_CREAT | O_EXCL | O_BINARY, S_IREAD | S_IWRITE);
    if (f < 0) {
        say("That name is in use: choose another");
        return 0;
    }
    bad = write(f, mml, n) != (int)n;
    if (close(f))
        bad = 1;
    if (bad)
        remove(path);
    say(bad ? "Disk error: check space and write protection" : "MML exported");
    return !bad;
}

static int copyMML(void)
{
    unsigned n = BPMML(&pat, mml, sizeof mml);
    HANDLE h;
    LPSTR to;

    if (!n) {
        say("Imported effects have no MML");
        return 0;
    }
    h = GlobalAlloc(GMEM_MOVEABLE | GMEM_DDESHARE, n + 1L);
    to = h ? GlobalLock(h) : NULL;
    if (!to) {
        if (h)
            GlobalFree(h);
        say("Not enough memory");
        return 0;
    }
    lstrcpy(to, mml);
    GlobalUnlock(h);
    if (!OpenClipboard(win)) {
        GlobalFree(h);
        say("The clipboard is busy: try again");
        return 0;
    }
    EmptyClipboard();
    SetClipboardData(CF_TEXT, h);
    CloseClipboard();
    say("MML copied");
    return 1;
}

static void view(void)
{
    int i;
    RECT r;

    mmlView = !mmlView;
    if (mmlView && !mmlEdit)
        mmlEdit = CreateWindow("edit", "", WS_CHILD | WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL,
                               2, gy - 6, gx + 8 * gw - 4, 5 * gh + 5, win, (HMENU)IDC_MML, instance, NULL);
    if (!mmlEdit)
        mmlView = 0;
    for (i = 0; i < 40; i++)
        PnFlag(400 + i, F_HIDDEN, mmlView);
    for (i = 0; i < 5; i++)
        PnFlag(TAG(i), F_HIDDEN, mmlView);
    for (i = 0; i < 40; i++)                    /* the edit window or one fill covers them */
        if (mmlView)
            PnGet(400 + i)->dirty = 0;
    for (i = 0; i < 5 && mmlView; i++)
        PnGet(TAG(i))->dirty = 0;
    PnSet(IDM_VIEW, NULL, -1, mmlView ? K_BACK : K_SOFT, mmlView ? K_SOFT : K_BACK);
    showAll();
    if (mmlEdit)
        ShowWindow(mmlEdit, mmlView ? SW_SHOW : SW_HIDE);
    if (!mmlView) {
        SetRect(&r, 0, gy - 6, gx + 8 * gw, gy + 5 * gh);
        InvalidateRect(win, &r, TRUE);
    }
    cursorGone = 1;
    SetFocus(win);
}

static void about(int keys)
{
    stop();
    ask(keys ? "F5 play or stop, F6 pause, Esc stop\nArrows choose, Space sets a note\n+ and - change it (Ctrl: an octave)\n"
               "PgUp and PgDn change the tempo\nI sound, M mute, E effect, V MML\nCtrl+O open, Ctrl+S save, Ctrl+Z undo" :
               "Tandy Beats Lab\nThree tones, drums and the PC speaker\n\nDWA: DAWs With Attitude\nStraight Outta LLMompton\nProduced by Dr. DRAM", BOX_OK);
}

/* ---- window --------------------------------------------------------------- */

static void layout(HWND w)
{
    RECT r;
    int u = pnX > 1 ? 2 : 1, l, c, cw, y, h, tag, row;

    GetClientRect(w, &r);
    cw = r.right;
    row = r.bottom >= 140 ? 16 : 14;
    y = 2;
    h = row - 1;
    if (pnX) {                                  /* 320 and 640 pixels: the same picture */
        PnAdd(IDM_PLAY, 2 * u, y, 46 * u, h, S_KEY, K_LIT, K_BACK, "\1Play", F_BUTTON);
        PnAdd(IDM_STOP, 50 * u, y, 20 * u, h, S_KEY, K_TEXT, K_BACK, "\2", F_BUTTON);
        PnAdd(IDM_PAUSE, 72 * u, y, 20 * u, h, S_KEY, K_WARN, K_BACK, "\3", F_BUTTON);
        PnAdd(IDC_NAME, 96 * u, y, 106 * u, h, S_LEFT, K_LIT, K_WELL, "", 0);
        PnAdd(IDM_SLOWER, 206 * u, y, 16 * u, h, S_KEY, K_SOFT, K_BACK, "-", F_BUTTON);
        PnAdd(IDC_TEMPO, 223 * u, y, 28 * u, h, S_LABEL | S_FIXED, K_LIT, K_WELL, "", 0);
        PnAdd(IDM_FASTER, 252 * u, y, 16 * u, h, S_KEY, K_SOFT, K_BACK, "+", F_BUTTON);
        PnAdd(IDM_SPEAKER, 272 * u, y, cw - 274 * u, h, S_KEY, K_SOFT, K_BACK, "\5PIT", F_BUTTON);
        tag = 46 * u;
        gx = 50 * u;
        gw = (cw - gx) / 8;
        pw = gw - 2 * u;
    } else {
        PnAdd(IDM_PLAY, 1, y, 22, h, S_KEY, K_LIT, K_BACK, "\1", F_BUTTON);
        PnAdd(IDM_STOP, 24, y, 15, h, S_KEY, K_TEXT, K_BACK, "\2", F_BUTTON);
        PnAdd(IDM_PAUSE, 40, y, 15, h, S_KEY, K_WARN, K_BACK, "\3", F_BUTTON);
        PnAdd(IDM_SLOWER, 58, y, 12, h, S_KEY, K_SOFT, K_BACK, "-", F_BUTTON);
        PnAdd(IDC_TEMPO, 71, y, 26, h, S_LABEL | S_FIXED, K_LIT, K_WELL, "", 0);
        PnAdd(IDM_FASTER, 98, y, 12, h, S_KEY, K_SOFT, K_BACK, "+", F_BUTTON);
        PnAdd(IDM_SPEAKER, 113, y, cw - 114, h, S_KEY, K_SOFT, K_BACK, "\5PIT", F_BUTTON);
        tag = 21;
        gx = 23;
        gw = (cw - gx) / 8;
        pw = gw - 2;
    }
    y += row + 1;
    for (c = 0; c < 8; c++)
        PnAdd(LED(c), gx + c * gw + 2 * u, y, pw - 4 * u, 4, S_DOT, K_SOFT, K_BACK, "", 0);
    gy = y + 7;
    l = r.bottom - gy - 2 * row - 1;            /* what is left for five lanes */
    gh = l / 5 > 24 ? 24 : l / 5;
    ph = gh - 2;
    for (l = 0; l < 5; l++) {
        PnAdd(TAG(l), pnX ? 2 * u : 1, gy + l * gh, tag, ph, S_PAD, K_BACK, K_L1 + l, "", F_BUTTON);
        for (c = 0; c < 8; c++)
            PnAdd(PAD(l, c), gx + c * gw, gy + l * gh, pw, ph, S_DOT, K_SOFT, K_WELL, "", F_CELL);
    }
    y = gy + 5 * gh + 1;
    if (pnX) {
        PnAdd(IDM_LOWER, 2 * u, y, 16 * u, h, S_KEY, K_SOFT, K_BACK, "-", F_BUTTON);
        PnAdd(IDC_NOTE, 19 * u, y, 30 * u, h, S_LABEL | S_FIXED, K_L1, K_WELL, "", 0);
        PnAdd(IDM_HIGHER, 50 * u, y, 16 * u, h, S_KEY, K_SOFT, K_BACK, "+", F_BUTTON);
        PnAdd(IDM_SOUND, 70 * u, y, 48 * u, h, S_KEY, K_SOFT, K_BACK, "Sound", F_BUTTON);
        PnAdd(IDM_MUTE, 120 * u, y, 40 * u, h, S_KEY, K_SOFT, K_BACK, "Mute", F_BUTTON);
        PnAdd(IDM_EFFECT, 162 * u, y, 28 * u, h, S_KEY, K_SOFT, K_BACK, "FX", F_BUTTON);
        PnAdd(IDM_VIEW, 192 * u, y, 40 * u, h, S_KEY, K_SOFT, K_BACK, "MML", F_BUTTON);
        PnAdd(IDM_NEXTDEMO, 234 * u, y, 46 * u, h, S_KEY, K_SOFT, K_BACK, "Demo", F_BUTTON);
        PnAdd(IDM_OPEN, 282 * u, y, cw - 284 * u, h, S_KEY, K_SOFT, K_BACK, "\6", F_BUTTON);
    } else {
        PnAdd(IDM_LOWER, 1, y, 12, h, S_KEY, K_SOFT, K_BACK, "-", F_BUTTON);
        PnAdd(IDC_NOTE, 14, y, 26, h, S_LABEL | S_FIXED, K_L1, K_WELL, "", 0);
        PnAdd(IDM_HIGHER, 41, y, 12, h, S_KEY, K_SOFT, K_BACK, "+", F_BUTTON);
        PnAdd(IDM_SOUND, 55, y, 25, h, S_KEY, K_SOFT, K_BACK, "Sound", F_BUTTON);
        PnAdd(IDM_MUTE, 81, y, 23, h, S_KEY, K_SOFT, K_BACK, "Mute", F_BUTTON);
        PnAdd(IDM_VIEW, 105, y, 21, h, S_KEY, K_SOFT, K_BACK, "MML", F_BUTTON);
        PnAdd(IDM_NEXTDEMO, 127, y, cw - 128, h, S_KEY, K_SOFT, K_BACK, "Demo", F_BUTTON);
    }
    sayX = pnX ? 2 * u : 1;
    sayY = y + row;
    sayW = cw - 2 * sayX;
    sayH = r.bottom - sayY;
}

static void paintStatus(void)
{
    HDC dc = GetDC(win);

    PnLine(dc, sayX, sayY, sayW, sayH, K_SOFT, K_BACK, status);
    ReleaseDC(win, dc);
    sayWaits = 0;
}

/* One small thing per turn of the message loop: sound first, then input, then the next piece. */
static int drawOne(void)
{
    MSG g;

    if (preparing && !PnWaiting())
        return 0;
    if (PeekMessage(&g, NULL, WM_KEYFIRST, WM_KEYLAST, PM_NOREMOVE | PM_NOYIELD))
        return 1;
    if (!win || IsIconic(win))
        return 0;
    if (cursorShown != (mmlView ? -1 : lane * 8 + column) || cursorGone) {
        cursor();
        return 1;
    }
    if (PnDraw())
        return 1;
    if (sayWaits) {
        paintStatus();
        return 1;
    }
    return 0;
}

static int waiting(void)
{
    return win && !IsIconic(win) && (sayWaits || cursorGone || cursorShown != (mmlView ? -1 : lane * 8 + column) || PnWaiting());
}

static void command(HWND w, int id)
{
    char path[144];
    int l;

    if (id >= IDM_DEMO && id < IDM_DEMO + BP_DEMOS) {
        demo(id - IDM_DEMO);
        return;
    }
    if (id >= TAG(0) && id < TAG(5)) {          /* the lane's name: choose it, then its sound */
        l = id - TAG(0);
        if (l != lane) {
            go(l, column);
            return;
        }
        id = IDM_SOUND;
    }
    switch (id) {
    case IDM_PLAY:   if (playing || preparing) stop(); else play(); break;
    case IDM_STOP:   stop(); break;
    case IDM_PAUSE:  pauseSound(); break;
    case IDM_NEXTDEMO: demo((demoNow + 1) % BP_DEMOS); break;
    case IDM_NEW:
        if (mayLeave() && stop()) {
            BPDefault(&pat);
            memset(pat.note, 0, sizeof pat.note);
            strcpy(name, "New pattern");
            setFile("PATTERN.BTS");
            dirty = undoReady = muted = named = 0;
            showAll();
            say("Click pads to add notes");
        }
        break;
    case IDM_OPEN:
        strcpy(path, file);
        if (mayLeave() && fileBox(instance, w, "Open pattern", "BTS", path, 0) && openSong(path))
            named = 1;
        SetFocus(w);
        break;
    case IDM_SAVE:   saveSong(0); break;
    case IDM_SAVEAS: saveSong(1); break;
    case IDM_IMPORT:
        strcpy(path, file);
        if (fileBox(instance, w, "Import effect", "FXP", path, 0))
            importFX(path);
        SetFocus(w);
        break;
    case IDM_EXPORT:
        strcpy(path, file);
        strcpy(path + strlen(path) - 3, "MML");
        if (fileBox(instance, w, "Export MML", "MML", path, 1))
            exportMML(path);
        SetFocus(w);
        break;
    case IDM_COPY:   copyMML(); break;
    case IDM_EXIT:   PostMessage(w, WM_CLOSE, 0, 0L); break;
    case IDM_UNDO:
        if (undoReady) {
            BPAT now;
            now = pat;
            pat = before;
            before = now;
            dirty = 1;
            showAll();
            edited();
            say("Undone: once more brings it back");
        }
        break;
    case IDM_HIGHER: pitch(1); break;
    case IDM_LOWER:  pitch(-1); break;
    case IDM_REST:   keep(); put(lane, column, 0, 0); break;
    case IDM_EFFECT:
        if (!pat.loaded[lane]) {
            say("No effect in this lane: File, Import effect");
            break;
        }
        keep();
        l = !pat.trigger[lane][column];
        put(lane, column, l ? 60 : plainNote[lane], l);
        break;
    case IDM_SOUND:
        if (lane == 4) {
            command(w, IDM_SPEAKER);
            break;
        }
        if (lane == 3 || pat.loaded[lane]) {
            say(lane == 3 ? "+ and - choose the drum" : "This lane plays an imported effect");
            break;
        }
        keep();
        pat.program[lane] = (BYTE)((pat.program[lane] + 16) & 127);
        showLane(lane);
        edited();
        break;
    case IDM_MUTE:
        muted ^= 1 << lane;
        showLane(lane);
        if (playing || preparing)
            say("You will hear changes at the next Play");
        break;
    case IDM_CLEAR:
        keep();
        memset(pat.note[lane], 0, BP_STEPS);
        memset(pat.trigger[lane], 0, BP_STEPS);
        showLane(lane);
        showNote();
        edited();
        break;
    case IDM_SLOWER: tempo(pat.tempo < 50 ? -5 : -10); break;
    case IDM_FASTER: tempo(10); break;
    case IDM_SPEAKER:
        if (!stop())
            break;
        keep();
        pat.pit = (BYTE)!pat.pit;
        showSong();
        showLane(4);
        edited();
        say(pat.pit ? "Lane 5 plays on the PC speaker" : "PC speaker off: lane 5 is silent");
        break;
    case IDM_VIEW:   view(); break;
    case IDM_KEYS:   about(1); break;
    case IDM_ABOUT:  about(0); break;
    }
}

static int key(HWND w, WORD k)
{
    int ctrl = GetKeyState(VK_CONTROL) < 0;

    if (ctrl) {
        switch (k) {
        case 'S': command(w, IDM_SAVE); return 1;
        case 'O': command(w, IDM_OPEN); return 1;
        case 'N': command(w, IDM_NEW); return 1;
        case 'Z': command(w, IDM_UNDO); return 1;
        case 'C': command(w, IDM_COPY); return 1;
        }
    }
    switch (k) {
    case VK_ESCAPE: stop(); return 1;
    case VK_F5: command(w, IDM_PLAY); return 1;
    case VK_F6: pauseSound(); return 1;
    case VK_F1: about(1); return 1;
    case VK_F3: command(w, IDM_SPEAKER); return 1;
    case VK_PRIOR: tempo(10); return 1;
    case VK_NEXT: tempo(pat.tempo < 50 ? -5 : -10); return 1;
    case 'P': play(); return 1;
    case 'S': stop(); return 1;
    case 'D': command(w, IDM_NEXTDEMO); return 1;
    case 'V': view(); return 1;
    }
    if (mmlView)
        return 0;
    switch (k) {
    case VK_LEFT:  go(lane, (column + 7) & 7); return 1;
    case VK_RIGHT: go(lane, (column + 1) & 7); return 1;
    case VK_UP:    go((lane + 4) % 5, column); return 1;
    case VK_DOWN:  go((lane + 1) % 5, column); return 1;
    case VK_HOME:  go(lane, 0); return 1;
    case VK_END:   go(lane, 7); return 1;
    case VK_SPACE:
    case VK_RETURN: toggle(lane, column); return 1;
    case VK_ADD:
    case 0xbb: pitch(1); return 1;
    case VK_SUBTRACT:
    case 0xbd: pitch(-1); return 1;
    case VK_DELETE: command(w, IDM_REST); return 1;
    case 'I': command(w, IDM_SOUND); return 1;
    case 'M': command(w, IDM_MUTE); return 1;
    case 'E': command(w, IDM_EFFECT); return 1;
    }
    return 0;
}

static void mouse(unsigned m, LONG at)
{
    int i = PnHit((int)LOWORD(at), (int)HIWORD(at)) - 400;

    if (m == WM_LBUTTONUP) {
        if (drag >= 0)
            ReleaseCapture();
        drag = -1;
        return;
    }
    if (i < 0 || i >= 40 || (m == WM_MOUSEMOVE && (drag < 0 || drag == i)))
        return;
    go(i >> 3, i & 7);
    if (m == WM_RBUTTONDOWN)
        return;
    if (m != WM_MOUSEMOVE) {                    /* hold and drag to paint more of the same */
        toggle(lane, column);
        dragOn = pat.note[lane][column];
        SetCapture(win);
    } else if (!dragOn != !pat.note[lane][column] || dragOn)
        put(lane, column, dragOn ? (lane == drag >> 3 ? dragOn : pat.loaded[lane] ? 60 : plainNote[lane]) : 0, pat.loaded[lane] != 0);
    drag = i;
}

#ifdef SELFTEST
#include "BTTEST.H"
#endif

LONG FAR PASCAL WndProc(HWND w, unsigned m, WORD a, LONG b)
{
    PAINTSTRUCT ps;
    int i;

    switch (m) {
    case WM_CREATE:
        win = w;
        if (!PnStart(w, list, sizeof list / sizeof list[0])) {
            trouble = "Not enough memory. Close another program and try again.";
            return -1;
        }
        layout(w);
        timerReady = SetTimer(w, PULSE, 30, NULL) != 0;
        if (!timerReady) {
            trouble = "No Windows timer is free. Close another program and try again.";
            return -1;
        }
        showAll();
        transport();
        return 0;
    case WM_COMMAND:
        if (a != IDC_MML)
            command(w, a);
        return 0;
    case WM_INITMENUPOPUP:
        CheckMenuItem((HMENU)a, IDM_SPEAKER, pat.pit ? MF_CHECKED : MF_UNCHECKED);
        CheckMenuItem((HMENU)a, IDM_VIEW, mmlView ? MF_CHECKED : MF_UNCHECKED);
        CheckMenuItem((HMENU)a, IDM_MUTE, muted & (1 << lane) ? MF_CHECKED : MF_UNCHECKED);
        EnableMenuItem((HMENU)a, IDM_UNDO, undoReady ? MF_ENABLED : MF_GRAYED);
        EnableMenuItem((HMENU)a, IDM_PAUSE, playing ? MF_ENABLED : MF_GRAYED);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONUP:
    case WM_MOUSEMOVE:
        if (!PnMouse(m, b))
            mouse(m == WM_LBUTTONDBLCLK ? WM_LBUTTONDOWN : m, b);
        return 0;
    case WM_RBUTTONDOWN:
        mouse(m, b);
        return 0;
    case WM_KEYDOWN:
        key(w, a);
        return 0;
    case WM_TIMER:
        if (closing)
            stop();
        servicePlayback();
#ifdef SELFTEST
        testTick();
#endif
        return 0;
    case WM_ACTIVATE:
        if (!a && opened)
            stop();
        break;
    case WM_CANCELMODE:
        stop();
        return 0;
    case WM_PAINT:
        BeginPaint(w, &ps);
        if (IsIconic(w))
            PnTile(ps.hdc, 0, 0, 36, 32, S_LABEL, K_LIT, K_BACK, "\4");
        else {
            PnMark(&ps.rcPaint);
            cursorGone = 1;
            if (ps.rcPaint.bottom > sayY)
                sayWaits = 1;
        }
        EndPaint(w, &ps);
        return 0;
    case WM_QUERYENDSESSION:
        return stop() && mayLeave();
    case WM_ENDSESSION:
        if (a)
            stop();
        return 0;
    case WM_CLOSE:
        if (mayLeave() && stop())
            DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        KillTimer(w, PULSE);
        timerReady = 0;
        stop();
        for (i = 0; i < 40; i++)
            list[i].dirty = 0;
        win = NULL;
        PnStop();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(w, m, a, b);
}

int PASCAL WinMain(HINSTANCE inst, HINSTANCE previous, LPSTR cmd, int showHow)
{
    WNDCLASS wc;
    HWND w;
    MSG msg;
    int i, n;

    if (previous) {
        w = FindWindow("DWABeats", NULL);
        if (w) {
            ShowWindow(w, SW_RESTORE);
            SetActiveWindow(w);
        }
        return 0;
    }
    if (GetWinFlags() & WF_PMODE)
        return 2;
    (void)cmd;
    instance = inst;
    n = GetModuleFileName(inst, appdir, sizeof appdir);
    for (i = n - 1; i >= 0 && appdir[i] != '\\'; --i)
        ;
    if (i < 0 || i > 125)
        return 3;
    appdir[i + 1] = 0;
    BPDefault(&pat);
    BPDemo(&pat, 0);
    setFile(demoFile[0]);
    say(bindClock() ? "F5 plays. Click pads to change the beat" :
        oldClock ? "Close older players, then restart Windows" : "RAWCLK.DLL is missing: copy the whole kit");
    memset(&wc, 0, sizeof wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIcon(inst, "BEATS");
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = GetStockObject(BLACK_BRUSH);
    n = GetSystemMetrics(SM_CXSCREEN);
    wc.lpszMenuName = n < 320 ? "SMALL" : "BEATS";
    wc.lpszClassName = "DWABeats";
    if (!RegisterClass(&wc))
        return 4;
    w = CreateWindow("DWABeats", GetSystemMetrics(SM_CXSCREEN) < 320 ? "Beats Lab" : TITLE, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
                     0, 0, n > 640 ? 640 : n, n < 320 ? 200 : 182, NULL, NULL, inst, NULL);
    if (!w) {
        MessageBox(NULL, trouble, TITLE, MB_OK | MB_ICONEXCLAMATION);
        if (module)
            FreeLibrary(module);
        return 5;
    }
    ShowWindow(w, showHow);
    UpdateWindow(w);
    for (;;) {
        if (preparing || (playing && !paused) || waiting()) {
            if (!PeekMessage(&msg, NULL, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE | PM_NOYIELD) &&
                !PeekMessage(&msg, NULL, 0, 0, PM_REMOVE | PM_NOYIELD)) {
                servicePreparation();
                servicePlayback();
                if (!drawOne() && (!playing || paused || ending || debug(0) >= TCB_CAPACITY - BB_BATCH))
                    giveTime();
                continue;
            }
            if (msg.message == WM_QUIT)
                break;
        } else if (!GetMessage(&msg, NULL, 0, 0))
            break;
        if (msg.message == WM_KEYDOWN && msg.hwnd == mmlEdit && msg.wParam != VK_UP && msg.wParam != VK_DOWN &&
            msg.wParam != VK_PRIOR && msg.wParam != VK_NEXT)
            msg.hwnd = w;                       /* the MML text is for reading; keys still work */
        if (msg.message != WM_CHAR)
            TranslateMessage(&msg);
        if (msg.message != WM_CHAR || msg.hwnd != mmlEdit)
            DispatchMessage(&msg);
        servicePreparation();
        servicePlayback();
    }
    stop();
#ifdef SELFTEST
    testEnd();
#endif
    if (module)
        FreeLibrary(module);
    return 0;
}
