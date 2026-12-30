/* Tandy Effects Lab: sound effects for the Tandy sound chip and the PC speaker, on Windows 3.0 in
 * real mode. SPDX-License-Identifier: MIT
 *
 * FXCORE compiles and stores the effect; it and the transport protocol are those of
 * src/win30/EFFECTS, unchanged. This file is the window: a picture of the sound and a slider for
 * every number.
 */
#define WINVER 0x0300
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <io.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include "FXCORE.H"
#include "TIMECLK.H"
#include "TCBURST.H"
#include "TCXBASS.H"
#include "PANEL.H"
#include "BOX.H"
#include "FILEBOX.H"
#include "EFFECTS.RH"
#define TITLE "Tandy Effects Lab"
#define FIELDS 11                       /* the target is the PSG / speaker button */
#define NAME(i) (400 + (i))
#define SLIDE(i) (420 + (i))
#define VALUE(i) (440 + (i))

typedef WORD (FAR PASCAL *ZERO)(void);
typedef WORD (FAR PASCAL *ONE)(WORD);
typedef WORD (FAR PASCAL *PUT)(TCBURST FAR *);
typedef WORD (FAR PASCAL *XPUT)(TCXBURST FAR *);
static ZERO openFn, startFn, endFn, closeFn, pauseFn, resumeFn, continueFn, statusFn;
static ONE debugFn, xopenFn;
static PUT putFn;
static XPUT xputFn;

static HINSTANCE instance, module;
static HWND win;
static FXPATCH patch, before;
static FXCLIP clip;
static char appdir[144], file[144], name[16] = "COIN.FXP", status[64];
static int opened, playing, paused, dirty, named, undoReady, selected, closing;
static int compiled, wantPlay, wantScope, sayWaits, drag = -1;
static PNCTL list[56];
static int lit[FIELDS], redo;                   /* slider lengths as drawn; bits: draw again */
static int scX, scY, scW, scH, volH, sayX, sayY, sayW, sayH, slideW, slideH;
static char *trouble = "Windows could not make the window. Close another program and try again.";
/* what the sliders reach; FXCORE has the same limits and checks them */
static int low[FIELDS] = {19, -7800, 0, 0, 0, 1, 0, 0, 0, 1, 0};
static int high[FIELDS] = {7900, 7800, 2000, 20, 99, 100, 99, 15, 8, 100, 100};
static char *label[FIELDS] = {"PITCH HZ", "SLIDE", "VIBRATO", "VIB RATE", "ATTACK", "HOLD",
                              "RELEASE", "VOLUME", "NOISE", "GATE ON", "GATE OFF"};
static char *noise[9] = {"TONE", "HISS1", "HISS2", "HISS3", "HISS*", "BUZZ1", "BUZZ2", "BUZZ3", "BUZZ*"};
static char *preset[5] = {"COIN", "LASER", "BOOM", "JUMP", "BLIP"};
#ifdef SELFTEST
static int testing = 1;
#else
#define testing 0
#endif

static void say(char *s)
{
    if (strcmp(status, s)) {
        strncpy(status, s, sizeof status - 1);
        sayWaits = 1;
    }
}

/* ---- transport, as in EFFECTS/EFFECTS.C ----------------------------------- */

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
    debugFn = (ONE)GetProcAddress(module, (LPSTR)6L);
    pauseFn = (ZERO)GetProcAddress(module, (LPSTR)14L);
    resumeFn = (ZERO)GetProcAddress(module, (LPSTR)15L);
    continueFn = (ZERO)GetProcAddress(module, (LPSTR)11L);
    xopenFn = (ONE)GetProcAddress(module, (LPSTR)25L);
    xputFn = (XPUT)GetProcAddress(module, (LPSTR)26L);
    statusFn = (ZERO)GetProcAddress(module, (LPSTR)28L);
    if (openFn && putFn && endFn && startFn && closeFn && debugFn && pauseFn && resumeFn && continueFn &&
        xopenFn && xputFn && statusFn)
        return 1;
    FreeLibrary(module);
    module = 0;
    return 0;
}

static void transport(void)
{
    PnSet(IDM_PLAY, NULL, -1, playing ? K_BACK : K_LIT, playing ? K_LIT : K_BACK);
    PnSet(IDM_PAUSE, NULL, -1, paused ? K_BACK : K_WARN, paused ? K_WARN : K_BACK);
}

static int stop(void)
{
    int tries = 0;

    while (opened && closeFn())
        if (++tries == 40) {
            closing = 1;
            say("Stopping");
            return 0;
        }
    opened = playing = paused = closing = 0;
    transport();
    return 1;
}

static int fail(char *s)
{
    stop();
    say(s);
    return 0;
}

static int compile(void)
{
    if (!compiled)
        compiled = FXCompile(&patch, &clip);
    return compiled;
}

static int play(void)
{
    static TCXBURST b;
    unsigned t;
    WORD r;

    wantPlay = 0;
    if (!stop())
        return 0;
    if (!module)
        return fail("RAWCLK.DLL is missing: copy the whole kit");
    if (!compile())
        return fail("This effect cannot be played");
    r = clip.target ? xopenFn(1) : openFn();
    if (r)
        return fail("Another program has the sound");
    opened = 1;
    if (clip.target && statusFn())
        return fail("No speaker sound: start with GOFX from DOS");
    for (t = 0; t < clip.count; t++) {
        b.at = (DWORD)t * 3579545UL / 180UL;
        b.count = FXBytes(&clip, t, b.data);
        b.pitDivisor = clip.row[t].pit;
        r = clip.target ? xputFn(&b) : putFn((TCBURST FAR *)&b);
        if (r)
            return fail("Could not prepare the sound");
    }
    if (endFn() || startFn())
        return fail("No sound clock: start with GOFX from DOS");
    playing = 1;
    transport();
    return 1;
}

static void pauseSound(void)
{
    if (!playing)
        return;
    if (paused ? resumeFn() : pauseFn()) {
        fail("Pause did not work: sound released");
        return;
    }
    paused = !paused;
    transport();
}

static void service(void)
{
    if (closing)
        stop();
    if (!opened || !playing || paused || closing)
        return;
    if (debugFn(6))
        fail("Sound clock error: sound released");
    else if (debugFn(7))
        stop();
    else if (debugFn(1) && !debugFn(20) && continueFn())
        fail("Could not resume: sound released");
}

/* ---- the picture ---------------------------------------------------------- */

/* sixteen steps for every doubling: a musical ruler without floating point */
static int octave(DWORD v)
{
    int n = 0;
    while (v >= 32) {
        v >>= 1;
        n += 16;
    }
    return n + (int)v - 16;
}

static int height(FXROW *r)                     /* the same ruler for the chip and the speaker */
{
    return octave(clip.target ? (DWORD)r->pit * 4 : (DWORD)r->period * 128 / 3);
}

/* Two one-color pictures are put together in memory and shown with one blit each. */
static void drawScope(void)
{
    static BYTE bits[80 * 32];
    HDC dc = GetDC(win), m = CreateCompatibleDC(dc);
    HBITMAP map, was;
    int part, w = scW & ~15, h, x, y, row, bytes = w >> 3, off, k, top, level = 0, fresh, rest;
    int scatter = patch.v[FX_NOISE] && !patch.v[FX_TARGET];
    unsigned seed = 1;
    FXROW *r;
    BYTE bit;

    wantScope = 0;
    off = (scW - w) / 2;
    if (!compile() || !m)
        goto done;
    top = 999;                                  /* the picture shows this sound's own range, */
    k = 0;                                      /* but never less than an octave */
    for (x = 0, r = clip.row; x < (int)clip.count; x++, r++)
        if (clip.target ? r->pit : r->level < 15) {
            y = height(r);
            if (y < top)
                top = y;
            if (y > k)
                k = y;
        }
    k -= top;
    if (k < 16) {
        top -= (16 - k) / 2;
        k = 16;
    }
    for (part = 0; part < 2; part++) {
        h = part ? volH : scH - volH - 1;
        if (h > 32)
            h = 32;
        memset(bits, 0xff, bytes * h);
        for (x = rest = 0, r = clip.row, fresh = 1; x < w; x++) {
            for (; rest >= w; rest -= w, fresh = 1)    /* the next tick starts here */
                r++;
            rest += clip.count;
            if (clip.target ? !r->pit : r->level >= 15)
                continue;
            if (fresh) {                                /* the arithmetic, once for every tick */
                fresh = 0;
                if (part)
                    level = clip.target ? h / 4 : (int)r->level * h / 15;
                else if (scatter && (patch.v[FX_NOISE] & 3))
                    level = h / 2;
                else
                    level = (height(r) - top) * (h - 3) / k;
            }
            bit = (BYTE)~(0x80 >> (x & 7));
            y = level;
            if (part) {                                 /* how loud: filled from below */
                for (row = y * bytes + (x >> 3); row < h * bytes; row += bytes)
                    bits[row] &= bit;
                continue;
            }
            if (scatter) {                              /* noise: dots around the pitch */
                y += (int)((seed >> 5) & 15) - 8;
                seed = seed * 25173U + 13849U;
            }
            y = y < 0 ? 0 : y > h - 2 ? h - 2 : y;
            row = y * bytes + (x >> 3);
            bits[row] &= bit;
            bits[row + bytes] &= bit;
        }
        map = CreateBitmap(w, h, 1, 1, (LPSTR)bits);
        if (!map)
            break;
        was = SelectObject(m, map);
        SetTextColor(dc, pnRGB[part ? K_LIT : clip.target ? K_L5 : K_L1]);
        SetBkColor(dc, pnRGB[K_WELL]);
        BitBlt(dc, scX + off, part ? scY + scH - h : scY, w, h, m, 0, 0, SRCCOPY);
        SelectObject(m, was);
        DeleteObject(map);
    }
done:
    if (m)
        DeleteDC(m);
    ReleaseDC(win, dc);
}

/* The pitch sliders give the low half more room, as an ear does. */
static int reach(int i)                         /* the value as a length */
{
    long v, span = (long)high[i] - low[i], n;

    v = (long)(i == FX_LEVEL ? 15 - patch.v[i] : patch.v[i]) - low[i];
    if (i == FX_PITCH) {
        for (n = 0; n * n * span / slideW / slideW < v && n < slideW; n++)
            ;
        return (int)n;
    }
    return (int)(v * slideW / span);
}

static int valueAt(int i, int x)
{
    long span = (long)high[i] - low[i], v;
    int last = slideW - 1;                      /* the last pixel is the highest value */

    x = x < 0 ? 0 : x > last ? last : x;
    if (i == FX_PITCH)
        v = (long)x * x * (span / 10) / last / last * 10 + 20;
    else {
        v = low[i] + ((long)x * span + last / 2) / last;
        if (i == FX_SLIDE)
            v = v / 100 * 100;
        if (i == FX_DEPTH)
            v = v / 10 * 10;
    }
    if (i == FX_LEVEL)
        v = 15 - v;
    return i != FX_LEVEL && v < low[i] ? low[i] : v > high[i] ? high[i] : (int)v;
}

static void drawSlider(int i)
{
    HDC dc = GetDC(win);
    PNCTL *c = PnGet(SLIDE(i));
    int now = FXEnabled(&patch, i) ? reach(i) : 0, was = lit[i];

    redo &= ~(1 << i);
    lit[i] = now;
    if (now > was)
        PnFill(dc, c->x + was, c->y, now - was, c->h, K_LIT);
    else if (now < was)
        PnFill(dc, c->x + now, c->y, was - now, c->h, K_WELL);
    if (pnColors < 16)                          /* there is no gray trough: a line shows the length */
        PnFill(dc, c->x, c->y + c->h, slideW, 1, K_SOFT);
    ReleaseDC(win, dc);
}

static void showField(int i)
{
    char s[PN_TEXT];
    int on = FXEnabled(&patch, i);

    if (!on)
        strcpy(s, "-");
    else if (i == FX_NOISE)
        strcpy(s, noise[patch.v[i]]);
    else
        wsprintf(s, "%d", i == FX_LEVEL ? 15 - patch.v[i] : patch.v[i]);
    PnSet(VALUE(i), s, -1, on ? K_TEXT : K_SOFT, -1);
    PnSet(NAME(i), NULL, -1, i == selected ? K_BACK : on ? K_SOFT : (pnColors >= 16 ? K_WELL : K_SOFT), i == selected ? K_L1 : K_BACK);
    redo |= 1 << i;
}

static void showAll(void)
{
    char s[24];
    int i;

    for (i = 0; i < FIELDS; i++)
        showField(i);
    wsprintf(s, "%s%s", (LPSTR)name, (LPSTR)(dirty ? " *" : ""));
    PnSet(IDC_NAME, s, -1, -1, -1);
    i = patch.v[FX_TARGET];
    PnSet(IDM_TARGET, i ? "\5Speaker" : "PSG chip", -1, i ? K_BACK : K_SOFT, i ? K_L5 : K_BACK);
}

static void showLength(void)
{
    char s[60];
    unsigned n = (clip.count - 1) * 10 / 6;
    wsprintf(s, "%u.%02u seconds%s", n / 100, n % 100,
             (LPSTR)(patch.v[FX_NOISE] && !(patch.v[FX_NOISE] & 3) && !patch.v[FX_TARGET] ? "; the noise follows the pitch" : ""));
    say(s);
}

/* The patch changed: sound first, then the picture, both when no key is waiting. */
static void changed(int hear)
{
    compiled = 0;
    dirty = 1;
    showAll();
    wantScope = 1;
    if (hear)
        wantPlay = 1;
}

static void keep(void)
{
    before = patch;
    undoReady = 1;
}

/* ---- commands ------------------------------------------------------------- */

static int ask(char *text, int type)
{
    int r = box(instance, win, text, TITLE, type);
    SetFocus(win);
    return r;
}

static char *leaf(char *path)
{
    char *s = strrchr(path, '\\');
    return s ? s + 1 : path;
}

static int savePatch(int as);
static int mayLeave(void)
{
    int r;
    if (!dirty || testing)
        return 1;
    r = ask("Save the changes to this effect?", BOX_YESNOCANCEL);
    return r == IDNO || (r == IDYES && savePatch(0));
}

static int savePatch(int as)
{
    char path[144];
    int r;

    strcpy(path, file);
    if ((as || !named) && !testing && !fileBox(instance, win, "Save effect", "FXP", path, 1)) {
        SetFocus(win);
        return 0;
    }
    SetFocus(win);
    r = FXSave(&patch, path, 0);
    if (r == 3) {
        if (strcmp(path, file) && !testing &&
            ask("That name is in use. Replace it? The old effect becomes a .BAK file.", BOX_YESNO) != IDYES)
            return 0;
        r = FXSave(&patch, path, 1);
    }
    if (r) {
        say(r == 4 ? "Not saved: the old effect is in the .BAK file" : "Disk error: check space and write protection");
        return 0;
    }
    strcpy(file, path);
    strcpy(name, leaf(path));
    dirty = 0;
    named = 1;
    showAll();
    say("Saved");
    return 1;
}

static int openPatch(char *path)
{
    FXPATCH p;

    if (FXLoad(&p, path)) {
        say("That is not an effect: nothing changed");
        return 0;
    }
    if (!stop())
        return 0;
    patch = p;
    strcpy(file, path);
    strcpy(name, leaf(path));
    changed(!testing);
    dirty = undoReady = 0;
    named = 1;
    showAll();
    return 1;
}

static int exportHeader(char *path)
{
    int fd, bad;
    FILE *f;

    if (!compile())
        return 0;
    fd = open(path, O_WRONLY | O_CREAT | O_EXCL | O_BINARY, S_IREAD | S_IWRITE);
    if (fd < 0) {
        say("That name is in use: choose another");
        return 0;
    }
    f = fdopen(fd, "wb");
    if (!f) {
        close(fd);
        remove(path);
        say("Disk error: check space and write protection");
        return 0;
    }
    bad = !FXHeader(&clip, f);
    if (fclose(f))
        bad = 1;
    if (bad)
        remove(path);
    say(bad ? "Disk error: check space and write protection" : "C header exported: use it with FXPLAY.H");
    return !bad;
}

static void setValue(int i, int v)
{
    if (!FXEnabled(&patch, i) || patch.v[i] == v)
        return;
    patch.v[i] = v;
    changed(1);
}

static void adjust(int by)
{
    if (!FXEnabled(&patch, selected))
        return;
    keep();
    FXAdjust(&patch, selected, selected == FX_LEVEL ? -by : by);
    changed(1);
}

static void choose(int i)
{
    int was = selected;
    if (i == was)
        return;
    selected = i;
    showField(was);
    showField(i);
    redo &= ~(1 << was | 1 << i);
}

static void about(int keys)
{
    stop();
    ask(keys ? "F5 play, F6 pause, Esc stop\nUp and Down choose a slider\nLeft and Right move it\n1 to 5 presets, R random, M mutate\n"
               "T chip or PC speaker\nCtrl+O open, Ctrl+S save, Ctrl+Z undo\n60 ticks are one second" :
               "Tandy Effects Lab\nCoins, lasers and explosions for the\nTandy sound chip and the PC speaker\n\nThe C header plays with FXPLAY.H and libtandy", BOX_OK);
}

static void command(HWND w, int id)
{
    char path[144];
    int target;

    if (id >= IDM_PRESET && id < IDM_PRESET + 5) {
        if (named && !mayLeave())               /* an unnamed trial comes back with Undo */
            return;
        keep();
        target = patch.v[FX_TARGET];
        FXPreset(&patch, id - IDM_PRESET);
        patch.v[FX_TARGET] = target;
        strcpy(name, preset[id - IDM_PRESET]);
        strcat(name, ".FXP");
        strcpy(file, appdir);
        strcat(file, name);
        named = 0;
        changed(1);
        dirty = 0;
        showAll();
        return;
    }
    switch (id) {
    case IDM_PLAY:   if (playing && !paused) stop(); else if (paused) pauseSound(); else wantPlay = 1; break;
    case IDM_STOP:   wantPlay = 0; stop(); break;
    case IDM_PAUSE:  pauseSound(); break;
    case IDM_RANDOM:
    case IDM_MUTATE:
        keep();
        FXRandom(&patch, id == IDM_MUTATE);
        changed(1);
        break;
    case IDM_TARGET:
        keep();
        patch.v[FX_TARGET] = !patch.v[FX_TARGET];
        changed(1);
        break;
    case IDM_OPEN:
        strcpy(path, file);
        if (mayLeave() && fileBox(instance, w, "Open effect", "FXP", path, 0))
            openPatch(path);
        SetFocus(w);
        break;
    case IDM_SAVE:   savePatch(0); break;
    case IDM_SAVEAS: savePatch(1); break;
    case IDM_EXPORT:
        strcpy(path, file);
        strcpy(path + strlen(path) - 3, "H");
        if (fileBox(instance, w, "Export C header", "H", path, 1))
            exportHeader(path);
        SetFocus(w);
        break;
    case IDM_UNDO:
        if (undoReady) {
            FXPATCH now;
            now = patch;
            patch = before;
            before = now;
            changed(1);
        }
        break;
    case IDM_MORE:   adjust(1); break;
    case IDM_LESS:   adjust(-1); break;
    case IDM_EXIT:   PostMessage(w, WM_CLOSE, 0, 0L); break;
    case IDM_KEYS:   about(1); break;
    case IDM_ABOUT:  about(0); break;
    }
}

static void key(HWND w, WORD k)
{
    int i = selected;

    if (GetKeyState(VK_CONTROL) < 0) {
        if (k == 'S') command(w, IDM_SAVE);
        if (k == 'O') command(w, IDM_OPEN);
        if (k == 'Z') command(w, IDM_UNDO);
        return;
    }
    switch (k) {
    case VK_ESCAPE: command(w, IDM_STOP); break;
    case VK_SPACE:
    case VK_RETURN:
    case VK_F5: wantPlay = 1; break;
    case VK_F6: pauseSound(); break;
    case VK_F1: about(1); break;
    case 'R': command(w, IDM_RANDOM); break;
    case 'M': command(w, IDM_MUTATE); break;
    case 'T': command(w, IDM_TARGET); break;
    case VK_LEFT:
    case VK_SUBTRACT:
    case 0xbd: adjust(-1); break;
    case VK_RIGHT:
    case VK_ADD:
    case 0xbb: adjust(1); break;
    case VK_PRIOR: adjust(10); break;
    case VK_NEXT: adjust(-10); break;
    case VK_UP:
    case VK_DOWN:
        do
            i = (i + (k == VK_UP ? FIELDS - 1 : 1)) % FIELDS;
        while (!FXEnabled(&patch, i));
        choose(i);
        break;
    default:
        if (k >= '1' && k <= '5')
            command(w, IDM_PRESET + k - '1');
    }
}

static void mouse(unsigned m, LONG at)
{
    int x = (int)LOWORD(at), i = PnHit(x, (int)HIWORD(at));
    PNCTL *c;

    if (m == WM_LBUTTONUP) {
        if (drag >= 0)
            ReleaseCapture();
        drag = -1;
        return;
    }
    if (m == WM_LBUTTONDOWN) {
        i -= i >= VALUE(0) ? VALUE(0) : i >= SLIDE(0) ? SLIDE(0) : NAME(0);
        if (i < 0 || i >= FIELDS || !FXEnabled(&patch, i))
            return;
        choose(i);
        c = PnGet(SLIDE(i));
        if (x < c->x || x >= c->x + c->w)
            return;
        keep();
        drag = i;
        SetCapture(win);
    } else if (drag < 0)
        return;
    setValue(drag, valueAt(drag, x - PnGet(SLIDE(drag))->x));
}

/* ---- window --------------------------------------------------------------- */

static void layout(HWND w)
{
    RECT r;
    int u = pnX > 1 ? 2 : 1, i, x, y, cw, colw, rowh, nameW, valueW, tiny, h = 15, small = !pnX;

    GetClientRect(w, &r);
    cw = r.right;
    y = 2;
    if (!small) {
        PnAdd(IDM_PLAY, 2 * u, y, 46 * u, h, S_KEY, K_LIT, K_BACK, "\1Play", F_BUTTON);
        PnAdd(IDM_STOP, 50 * u, y, 20 * u, h, S_KEY, K_TEXT, K_BACK, "\2", F_BUTTON);
        PnAdd(IDM_PAUSE, 72 * u, y, 20 * u, h, S_KEY, K_WARN, K_BACK, "\3", F_BUTTON);
        PnAdd(IDC_NAME, 96 * u, y, 100 * u, h, S_LEFT, K_LIT, K_WELL, "", 0);
        PnAdd(IDM_RANDOM, 200 * u, y, 20 * u, h, S_KEY, K_SOFT, K_BACK, "\11", F_BUTTON);
        PnAdd(IDM_MUTATE, 222 * u, y, 22 * u, h, S_KEY, K_SOFT, K_BACK, "+/-", F_BUTTON);
        PnAdd(IDM_TARGET, 246 * u, y, cw - 248 * u, h, S_KEY, K_SOFT, K_BACK, "", F_BUTTON);
    } else {
        PnAdd(IDM_PLAY, 1, y, 22, h, S_KEY, K_LIT, K_BACK, "\1", F_BUTTON);
        PnAdd(IDM_STOP, 24, y, 15, h, S_KEY, K_TEXT, K_BACK, "\2", F_BUTTON);
        PnAdd(IDM_PAUSE, 40, y, 15, h, S_KEY, K_WARN, K_BACK, "\3", F_BUTTON);
        PnAdd(IDM_RANDOM, 58, y, 20, h, S_KEY, K_SOFT, K_BACK, "\11", F_BUTTON);
        PnAdd(IDM_MUTATE, 79, y, 20, h, S_KEY, K_SOFT, K_BACK, "+/-", F_BUTTON);
        PnAdd(IDM_TARGET, 102, y, cw - 103, h, S_KEY, K_SOFT, K_BACK, "", F_BUTTON);
    }
    y += h + 2;
    for (i = 0; i < 5; i++) {
        x = small ? 1 : 2 * u;
        PnAdd(IDM_PRESET + i, x + i * ((cw - 2 * x) / 5), y, (cw - 2 * x) / 5 - 2 * u, 14, S_PAD | S_FIXED, K_BACK, K_L1 + i, preset[i], F_BUTTON);
    }
    y += 16;
    sayH = 12;
    scX = small ? 1 : 2 * u;
    scW = cw - 2 * scX;
    scY = y;
    rowh = small ? 10 : 11;
    scH = r.bottom - y - sayH - 6 * rowh - 2;
    if (scH > 46)
        scH = 46;
    volH = scH / 3;
    y += scH + 2;
    colw = cw / 2;
    nameW = small ? 33 : 70 * u;
    valueW = small ? 23 : 40 * u;
    tiny = small ? S_MINI : 0;
    slideW = colw - nameW - valueW - (small ? 5 : 6 * u);
    slideH = 6;
    for (i = 0; i < FIELDS; i++) {
        x = (i / 6) * colw + (small ? 1 : 2 * u);
        PnAdd(NAME(i), x, y + (i % 6) * rowh, nameW, small ? 9 : rowh, S_LEFT | tiny, K_SOFT, K_BACK, label[i], F_CELL);
        PnAdd(SLIDE(i), x + nameW + u, y + (i % 6) * rowh + 2, slideW, slideH, S_BAR, K_BACK, K_WELL, "", F_CELL);
        PnAdd(VALUE(i), x + nameW + slideW + 3 * u, y + (i % 6) * rowh, valueW, small ? 9 : rowh, S_LEFT | tiny, K_TEXT, K_BACK, "", F_CELL);
    }
    sayX = scX;
    sayW = scW;
    sayY = r.bottom - sayH;
}

static int slidersWait(void)
{
    int i;
    for (i = 0; i < FIELDS; i++)
        if (redo & (1 << i))
            return i + 1;
    return 0;
}

static int waiting(void)
{
    return win && (wantPlay || (!IsIconic(win) && (wantScope || sayWaits || redo || PnWaiting())));
}

static int drawOne(void)
{
    MSG g;
    HDC dc;
    int i;

    if (PeekMessage(&g, NULL, WM_KEYFIRST, WM_KEYLAST, PM_NOREMOVE | PM_NOYIELD))
        return 1;
    if (!win)
        return 0;
    if (wantPlay) {
        if (play())
            showLength();
        return 1;
    }
    if (IsIconic(win))
        return 0;
    for (i = 0; i < FIELDS; i++)                /* a repainted trough has lost its bar */
        if (PnGet(SLIDE(i))->dirty) {
            lit[i] = 0;
            redo |= 1 << i;
        }
    if (PnDraw())
        return 1;
    i = slidersWait();
    if (i) {
        drawSlider(i - 1);
        return 1;
    }
    if (wantScope) {
        drawScope();
        return 1;
    }
    if (sayWaits) {
        dc = GetDC(win);
        PnLine(dc, sayX, sayY, sayW, sayH, K_SOFT, K_BACK, status);
        ReleaseDC(win, dc);
        sayWaits = 0;
        return 1;
    }
    return 0;
}

#ifdef SELFTEST
#include "FXTEST.H"
#endif

LONG FAR PASCAL WndProc(HWND w, unsigned m, WORD a, LONG b)
{
    PAINTSTRUCT ps;

    switch (m) {
    case WM_CREATE:
        win = w;
        if (!PnStart(w, list, sizeof list / sizeof list[0])) {
            trouble = "Not enough memory. Close another program and try again.";
            return -1;
        }
        layout(w);
        if (!SetTimer(w, 1, 60, NULL)) {
            trouble = "No Windows timer is free. Close another program and try again.";
            return -1;
        }
        showAll();
        transport();
        wantScope = 1;
        return 0;
    case WM_COMMAND:
        command(w, a);
        return 0;
    case WM_INITMENUPOPUP:
        CheckMenuItem((HMENU)a, IDM_TARGET, patch.v[FX_TARGET] ? MF_CHECKED : MF_UNCHECKED);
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
    case WM_KEYDOWN:
        key(w, a);
        return 0;
    case WM_TIMER:
        service();
#ifdef SELFTEST
        testTick();
#endif
        return 0;
    case WM_ACTIVATE:
        if (!a) {
            wantPlay = 0;
            stop();
        }
        break;
    case WM_CANCELMODE:
        stop();
        return 0;
    case WM_PAINT:
        BeginPaint(w, &ps);
        PnMark(&ps.rcPaint);
        if (ps.rcPaint.top < scY + scH && ps.rcPaint.bottom > scY)
            wantScope = 1;
        if (ps.rcPaint.bottom > sayY)
            sayWaits = 1;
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
        KillTimer(w, 1);
        stop();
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

    (void)cmd;
    if (previous) {
        w = FindWindow("TandyEffects", NULL);
        if (w) {
            ShowWindow(w, SW_RESTORE);
            SetActiveWindow(w);
        }
        return 0;
    }
    if (GetWinFlags() & WF_PMODE)
        return 2;
    instance = inst;
    n = GetModuleFileName(inst, appdir, sizeof appdir);
    for (i = n - 1; i >= 0 && appdir[i] != '\\'; --i)
        ;
    if (i < 0 || i > 125)
        return 3;
    appdir[i + 1] = 0;
    strcpy(file, appdir);
    strcat(file, name);
    FXPreset(&patch, 0);
    say(bindClock() ? "Click a preset, then drag the sliders" : "RAWCLK.DLL is missing: copy the whole kit");
    memset(&wc, 0, sizeof wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIcon(inst, "EFFECTS");
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = GetStockObject(BLACK_BRUSH);
    n = GetSystemMetrics(SM_CXSCREEN);
    wc.lpszMenuName = n < 320 ? "SMALL" : "EFFECTS";
    wc.lpszClassName = "TandyEffects";
    if (!RegisterClass(&wc))
        return 4;
    w = CreateWindow("TandyEffects", GetSystemMetrics(SM_CXSCREEN) < 320 ? "Effects Lab" : TITLE, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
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
        if (waiting()) {
            if (!PeekMessage(&msg, NULL, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE | PM_NOYIELD) &&
                !PeekMessage(&msg, NULL, 0, 0, PM_REMOVE | PM_NOYIELD)) {
                service();
                drawOne();
                continue;
            }
            if (msg.message == WM_QUIT)
                break;
        } else if (!GetMessage(&msg, NULL, 0, 0))
            break;
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }
    stop();
#ifdef SELFTEST
    testEnd();
#endif
    if (module)
        FreeLibrary(module);
    return 0;
}
