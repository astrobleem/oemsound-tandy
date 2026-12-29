/* Mini Piano for Windows 3.0 in real mode on an 8088. GPL-3.0-or-later, like the original.
 *
 * The rules about held notes (PIANO.C), the instrument driver (MIDIMAP.DRV) and the speaker voice
 * (PITCLNT.H) are those of the published piano, unchanged. This file is the window, plus the choice
 * of sounds, a small recorder and the name of the chord.
 */
#define WINVER 0x0300
#include <windows.h>
#include <string.h>
#include "MIDIAPI.H"
#include "PIANO.H"
#include "PITCLNT.H"
#include "PANEL.H"
#include "BOX.H"
#include "MINIPIAN.RH"
#define TITLE "Mini Piano"
#define WATCH 1
#define SYNTH 2
#define KEYCAP(i) (400 + (i))                   /* 0 to 12: C to C */
#define TAPE 400

static HINSTANCE instance, module;
static HWND win;
static MIDIPROC midi;
static DEBUGPROC debug;
static PI_STATE state;
static PIT_CLIENT pit;
static int pitOn, opened, active, mouseDown, sound, backWaits = 1, sayWaits;
static PNCTL list[32];
static char status[64];
static int kx, ky, ww, wh, bw, bh, sayX, sayY, sayW, sayH;
static BYTE white[8] = {0, 2, 4, 5, 7, 9, 11, 12}, black[5] = {1, 3, 6, 8, 10};
static BYTE after[5] = {1, 2, 4, 5, 6};         /* the white key to the right of a black one */
static char *cap = "AWSEDFTGYHUJK";
static char *soundName[8] = {"Keys", "Organ", "Bass", "Pad", "Reed", "Lead", "Bell", "Hit"};
static char *noteName[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static struct { WORD at; BYTE source, note; } tape[TAPE];       /* note 0: released */
static int taped, taping, replay, replayAt;
static DWORD tapeStart;
static char *trouble = "Windows could not make the window. Close another program and try again.";

static void showKey(int i);
static void showTop(void);

static void say(char *s)
{
    if (strcmp(status, s)) {
        strncpy(status, s, sizeof status - 1);
        sayWaits = 1;
    }
}

/* ---- the driver, as in the published piano -------------------------------- */

static DWORD message(WORD m, DWORD v)
{
    return midi ? midi(0, m, MIDI_COOKIE, v, 0L) : MMSYSERR_ERROR;
}

static void releaseDriver(void)
{
    if (opened) {
        if (pit.proc)
            PitClientOff(&pit, 1);
        message(MODM_RESET, 0L);
        message(MODM_CLOSE, 0L);
        opened = 0;
    }
    PitClientForget(&pit);
}

static void releaseMouse(void)
{
    mouseDown = 0;
    if (win)
        KillTimer(win, WATCH);
    if (win && GetCapture() == win)
        ReleaseCapture();
}

/* the fourth voice: the speaker takes a held note that the chip has no room for */
static int syncPit(void)
{
    unsigned n, a, b, c, chosen = 0;

    if (!pitOn || !opened || !state.held) {
        if (pit.note && opened)
            return PitClientOff(&pit, 1) == 0;
        PitClientForget(&pit);
        return 1;
    }
    if (!debug)
        return 0;
    a = debug(4);
    b = debug(5);
    c = debug(6);
    for (n = 45; n <= 96; n++)
        if (state.refs[n] && n != a && n != b && n != c) {
            chosen = n;
            break;
        }
    return (chosen ? PitClientNote(&pit, opened, chosen) : pit.note ? PitClientOff(&pit, opened) : 0) == 0;
}

/* Which chord is it? Every held note may be the root, so inversions are found too. */
static void nameChord(void)
{
    static struct { BYTE a, b; char *name; } kind[6] = {{4, 7, ""}, {3, 7, "m"}, {3, 6, " dim"}, {4, 8, " aug"}, {5, 7, " sus4"}, {2, 7, " sus2"}};
    char s[64];
    BYTE at[12];
    int i, k, n = 0, count = 0;

    memset(at, 0, sizeof at);
    s[0] = 0;
    for (i = 0; i < 128; i++)
        if (state.refs[i]) {
            if (n < 6) {
                wsprintf(s + strlen(s), "%s%s%d", (LPSTR)(n ? " " : ""), (LPSTR)noteName[i % 12], i / 12 - 1);
                n++;
            }
            if (!at[i % 12])
                count++;
            at[i % 12] = 1;
        }
    if (!n) {
        say(taping ? "Recording" : "Play the keys, or hold the mouse on them");
        return;
    }
    if (count == 3)
        for (i = 0; i < 12; i++)
            for (k = 0; k < 6; k++)
                if (at[i] && at[(i + kind[k].a) % 12] && at[(i + kind[k].b) % 12]) {
                    wsprintf(s + strlen(s), "   %s%s", (LPSTR)noteName[i], (LPSTR)kind[k].name);
                    say(s);
                    return;
                }
    say(s);
}

static int sendOutput(PI_OUT *o)
{
    unsigned i;
    int k;
    PI_OUT gone;

    for (i = 0; i < o->count && opened; i++)
        if (message(MODM_DATA, (DWORD)o->event[i].status | ((DWORD)o->event[i].note << 8) | ((DWORD)o->event[i].velocity << 16))) {
            releaseMouse();
            releaseDriver();
            pi_panic(&state, &gone);
            say("The driver stopped: press a key to try again");
            goto draw;
        }
    if (!syncPit()) {
        releaseMouse();
        releaseDriver();
        pi_panic(&state, &gone);
        say("The speaker was taken by another program");
        goto draw;
    }
    if (!state.held)
        releaseDriver();
    nameChord();
    for (k = 0; k < PI_KEYS; k++)
        showKey(k);
    return 1;
draw:
    for (k = 0; k < PI_KEYS; k++)
        showKey(k);
    return 0;
}

static void mute(char *why)
{
    PI_OUT o;

    releaseMouse();
    pi_panic(&state, &o);
    sendOutput(&o);
    releaseDriver();
    if (why)
        say(why);
}

static int setSound(void)
{
    return message(MODM_DATA, 0xc0L | ((DWORD)(sound * 16) << 8)) == 0L;
}

static int acquireDriver(void)
{
    TOPEN desc;
    DWORD cookie = 0, r;
    TCAPS caps;

    if (opened)
        return 1;
    if (!midi) {
        say("MIDIMAP.DRV is missing: copy the whole kit");
        return 0;
    }
    if (midi(0, MODM_GETDEVCAPS, 0L, (DWORD)(LPVOID)&caps, sizeof caps) || caps.wVoices != 3 || caps.vDriverVersion < 0x0102) {
        say("MIDIMAP.DRV is old: copy the whole kit");
        return 0;
    }
    desc.hMidi = 0;
    desc.dwCallback = desc.dwInstance = 0L;
    r = midi(0, MODM_OPEN, (DWORD)(LPVOID)&cookie, (DWORD)(LPVOID)&desc, 0L);
    if (r) {
        say(r == MMSYSERR_ALLOCATED ? "Another program has the sound" : "The sound driver did not open");
        return 0;
    }
    opened = 1;
    if (cookie != MIDI_COOKIE || message(MODM_SYNTHCONFIG, 3L) || !setSound()) {
        releaseDriver();
        say("MIDIMAP.DRV did not answer: copy the whole kit");
        return 0;
    }
    return 1;
}

/* ---- playing and the tape ------------------------------------------------- */

static void note(unsigned source, unsigned off, int octave)
{
    DWORD t = GetTickCount();

    if (!taping)
        return;
    if (!taped)
        tapeStart = t;
    if (taped >= TAPE || t - tapeStart > 65000UL) {
        taping = 0;
        showTop();
        say("The tape is full");
        return;
    }
    tape[taped].at = (WORD)(t - tapeStart);
    tape[taped].source = (BYTE)source;
    tape[taped].note = (BYTE)(off == 255 ? 0 : (octave + 1) * 12 + off);
    taped++;
}

static void press(unsigned source, unsigned off)
{
    PI_OUT o;

    if (!active || source >= PI_SOURCES || off >= PI_KEYS || (unsigned)state.source[source] == (state.octave + 1u) * 12u + off)
        return;
    if (!acquireDriver())
        return;
    note(source, off, state.octave);
    pi_press(&state, source, off, &o);
    sendOutput(&o);
}

static void release(unsigned source)
{
    PI_OUT o;

    if (source >= PI_SOURCES || !state.source[source])
        return;
    note(source, 255, 0);
    pi_release(&state, source, &o);
    sendOutput(&o);
}

static void stopReplay(void)
{
    if (replay) {
        replay = 0;
        mute(NULL);
        showTop();
    }
}

/* the tape presses the keys itself; an octave change on the tape is followed without a panic */
static void runTape(void)
{
    WORD t;
    int n;

    if (!replay)
        return;
    t = (WORD)(GetTickCount() - tapeStart);
    while (replayAt < taped && tape[replayAt].at <= t) {
        n = tape[replayAt].note;
        if (n) {
            n -= 12;
            state.octave = (BYTE)(n / 12 > PI_MAX_OCTAVE ? PI_MAX_OCTAVE : n / 12);
            press(tape[replayAt].source, n - state.octave * 12);
        } else
            release(tape[replayAt].source);
        replayAt++;
    }
    if (replayAt >= taped) {
        stopReplay();
        say("End of the tape");
    }
}

static void octave(int by)
{
    PI_OUT o;
    int i;

    releaseMouse();
    pi_octave(&state, by, &o);
    sendOutput(&o);
    for (i = 0; i < PI_KEYS; i++)
        showKey(i);
    showTop();
}

static void choose(int id)
{
    switch (id) {
    case IDM_LOWER:  stopReplay(); octave(-1); break;
    case IDM_HIGHER: stopReplay(); octave(1); break;
    case IDM_NEXTSOUND:
    case IDM_LASTSOUND:
        sound = (sound + (id == IDM_NEXTSOUND ? 1 : 7)) & 7;
        if (opened)
            setSound();
        showTop();
        break;
    case IDM_SPEAKER:
        mute(NULL);
        if (pitOn)
            pitOn = 0;
        else if (debug && PitClientDiscover(&pit) == 0)
            pitOn = 1;
        say(pitOn ? "A fourth note plays on the PC speaker" : debug ? "Three notes at a time" : "This sound driver has no speaker voice");
        showTop();
        break;
    case IDM_RECORD:
        stopReplay();
        taping = !taping;
        if (taping)
            taped = 0;
        say(taping ? "Recording: the tape starts with your first note" : taped ? "Recorded. P plays it" : "Nothing was recorded");
        showTop();
        break;
    case IDM_REPLAY:
        if (replay) {
            stopReplay();
            break;
        }
        taping = 0;
        if (!taped) {
            say("Record something first");
            showTop();
            break;
        }
        mute(NULL);
        replay = 1;
        replayAt = 0;
        tapeStart = GetTickCount();
        showTop();
        break;
    case IDM_STOP:
        stopReplay();
        taping = 0;
        mute("All notes off");
        showTop();
        break;
    case IDM_KEYS:
    case IDM_ABOUT:
        stopReplay();
        mute(NULL);
        box(instance, win, id == IDM_KEYS ? "A S D F G H J K: white keys\nW E T Y U: black keys\nLeft and Right change the octave\nUp and Down change the sound\n"
                                            "F3 speaker, R record, P play the tape\nEsc: all notes off" :
            "Mini Piano\nThree notes on the Tandy sound chip,\na fourth on the PC speaker\n\nGPL-3.0-or-later", TITLE, BOX_OK);
        SetFocus(win);
        break;
    case IDM_EXIT: PostMessage(win, WM_CLOSE, 0, 0L); break;
    }
}

/* ---- the picture ---------------------------------------------------------- */

static int isBlack(int i)
{
    int k;
    for (k = 0; k < 5; k++)
        if ((int)black[k] == i)
            return k + 1;
    return 0;
}

static void showKey(int i)
{
    int on = state.refs[(state.octave + 1) * 12 + i] != 0, b = isBlack(i), hue = K_L1 + (i * 3 + state.octave) % (pnColors >= 16 ? 5 : 4);

    if (on && pnColors < 4 && !b)               /* two colors: a held white key shows a black cap */
        PnSet(KEYCAP(i), NULL, S_PAD | S_FIXED, K_TEXT, K_BACK);
    else if (on)
        PnSet(KEYCAP(i), NULL, S_PAD | S_FIXED, K_BACK, hue);
    else
        PnSet(KEYCAP(i), NULL, S_LABEL | S_FIXED, b ? K_TEXT : K_BACK, !b ? K_TEXT : pnColors >= 16 ? K_WELL : K_BACK);
}

static void showTop(void)
{
    char s[24];

    wsprintf(s, "C%d - C%d", state.octave, state.octave + 1);
    PnSet(IDC_OCTAVE, s, -1, -1, -1);
    PnSet(IDC_SOUND, soundName[sound], -1, K_BACK, K_L1 + sound % 5);
    PnSet(IDM_SPEAKER, NULL, -1, pitOn ? K_BACK : K_SOFT, pitOn ? K_L5 : K_BACK);
    PnSet(IDM_RECORD, NULL, -1, taping ? K_BACK : K_HOT, taping ? K_HOT : K_BACK);
    PnSet(IDM_REPLAY, NULL, -1, replay ? K_BACK : K_LIT, replay ? K_LIT : K_BACK);
}

static void drawKeyboard(void)                  /* the keys without their letters */
{
    HDC dc = GetDC(win);
    int i, u = pnX > 1 ? 2 : 1, x;

    PnFill(dc, kx, ky, 8 * ww - u, wh, K_TEXT);
    for (i = 1; i < 8; i++)
        PnFill(dc, kx + i * ww - u, ky, u, wh, K_BACK);
    if (pnColors >= 16)
        PnFill(dc, kx, ky + wh - 2, 8 * ww - u, 2, K_SOFT);
    for (i = 0; i < 5; i++) {
        x = kx + after[i] * ww - bw / 2;
        PnFill(dc, x, ky, bw, bh, K_BACK);
        if (pnColors >= 16)
            PnFill(dc, x + 2 * u, ky, bw - 4 * u, bh - 3, K_WELL);
    }
    ReleaseDC(win, dc);
    backWaits = 0;
}

static void layout(HWND w)
{
    RECT r;
    char s[2];
    int u = pnX > 1 ? 2 : 1, small = !pnX, h = 15, i, b, x, cw;

    GetClientRect(w, &r);
    cw = r.right;
    if (!small) {
        PnAdd(IDM_LOWER, 2 * u, 2, 16 * u, h, S_KEY, K_SOFT, K_BACK, "\7", F_BUTTON);
        PnAdd(IDC_OCTAVE, 20 * u, 2, 58 * u, h, S_LABEL, K_LIT, K_WELL, "", 0);
        PnAdd(IDM_HIGHER, 80 * u, 2, 16 * u, h, S_KEY, K_SOFT, K_BACK, "\10", F_BUTTON);
        PnAdd(IDM_LASTSOUND, 102 * u, 2, 16 * u, h, S_KEY, K_SOFT, K_BACK, "\7", F_BUTTON);
        PnAdd(IDC_SOUND, 120 * u, 2, 52 * u, h, S_PAD, K_BACK, K_L1, "", 0);
        PnAdd(IDM_NEXTSOUND, 174 * u, 2, 16 * u, h, S_KEY, K_SOFT, K_BACK, "\10", F_BUTTON);
        PnAdd(IDM_SPEAKER, 196 * u, 2, 44 * u, h, S_KEY, K_SOFT, K_BACK, "\5PIT", F_BUTTON);
        PnAdd(IDM_RECORD, 246 * u, 2, 22 * u, h, S_KEY, K_HOT, K_BACK, "\12", F_BUTTON);
        PnAdd(IDM_REPLAY, 270 * u, 2, 22 * u, h, S_KEY, K_LIT, K_BACK, "\1", F_BUTTON);
        PnAdd(IDM_STOP, 294 * u, 2, cw - 296 * u, h, S_KEY, K_TEXT, K_BACK, "\2", F_BUTTON);
        ky = 20;
    } else {
        PnAdd(IDM_LOWER, 1, 2, 12, h, S_KEY, K_SOFT, K_BACK, "<", F_BUTTON);
        PnAdd(IDC_OCTAVE, 14, 2, 34, h, S_LABEL | S_MINI, K_LIT, K_WELL, "", 0);
        PnAdd(IDM_HIGHER, 49, 2, 12, h, S_KEY, K_SOFT, K_BACK, ">", F_BUTTON);
        PnAdd(IDM_LASTSOUND, 66, 2, 12, h, S_KEY, K_SOFT, K_BACK, "<", F_BUTTON);
        PnAdd(IDC_SOUND, 79, 2, 34, h, S_PAD | S_MINI, K_BACK, K_L1, "", 0);
        PnAdd(IDM_NEXTSOUND, 114, 2, 12, h, S_KEY, K_SOFT, K_BACK, ">", F_BUTTON);
        PnAdd(IDM_SPEAKER, 130, 2, cw - 131, h, S_KEY, K_SOFT, K_BACK, "PIT", F_BUTTON);
        PnAdd(IDM_RECORD, 1, 19, 40, h, S_KEY, K_HOT, K_BACK, "Record", F_BUTTON);
        PnAdd(IDM_REPLAY, 43, 19, 40, h, S_KEY, K_LIT, K_BACK, "Play", F_BUTTON);
        PnAdd(IDM_STOP, 85, 19, 40, h, S_KEY, K_TEXT, K_BACK, "Stop", F_BUTTON);
        ky = 37;
    }
    sayH = 13;
    sayX = small ? 1 : 2 * u;
    sayW = cw - 2 * sayX;
    sayY = r.bottom - sayH;
    kx = sayX;
    ww = sayW / 8;
    wh = sayY - ky - 2;
    bw = ww * 2 / 3;
    bh = wh * 3 / 5;
    s[1] = 0;
    for (i = 0; i < PI_KEYS; i++) {
        s[0] = cap[i];
        b = isBlack(i);
        for (x = 0; !b && (int)white[x] != i; x++)
            ;
        if (b)
            PnAdd(KEYCAP(i), kx + after[b - 1] * ww - bw / 2 + 3 * u, ky + bh - 18, bw - 6 * u, 13, S_LABEL | S_FIXED, K_TEXT, pnColors >= 16 ? K_WELL : K_BACK, s, F_CELL);
        else
            PnAdd(KEYCAP(i), kx + x * ww + 2 * u, ky + wh - 20, ww - 5 * u, 15, S_LABEL | S_FIXED, K_BACK, K_TEXT, s, F_CELL);
    }
}

static int keyAt(int x, int y)
{
    int i;

    if (x < kx || x >= kx + 8 * ww || y < ky || y >= ky + wh)
        return -1;
    if (y < ky + bh)
        for (i = 0; i < 5; i++)
            if (x >= kx + after[i] * ww - bw / 2 && x < kx + after[i] * ww - bw / 2 + bw)
                return black[i];
    return white[(x - kx) / ww];
}

static int key(unsigned m, WORD a, LONG b)
{
    int k;

    if (m == WM_KEYDOWN) {
        switch (a) {
        case VK_ESCAPE: choose(IDM_STOP); return 1;
        case VK_LEFT:   if (!(b & 0x40000000L)) choose(IDM_LOWER); return 1;
        case VK_RIGHT:  if (!(b & 0x40000000L)) choose(IDM_HIGHER); return 1;
        case VK_UP:     choose(IDM_LASTSOUND); return 1;
        case VK_DOWN:   choose(IDM_NEXTSOUND); return 1;
        case VK_F1:     choose(IDM_KEYS); return 1;
        case VK_F3:     if (!(b & 0x40000000L)) choose(IDM_SPEAKER); return 1;
        case 'R':       choose(IDM_RECORD); return 1;
        case 'P':       choose(IDM_REPLAY); return 1;
        }
    }
    if (b & 0x01000000L)
        return 0;
    k = pi_scan((unsigned)((b >> 16) & 255));   /* the place of the key, on any keyboard language */
    if (k < 0)
        return 0;
    if (m == WM_KEYDOWN) {
        if (!(b & 0x40000000L)) {
            stopReplay();
            press(k, k);
        }
    } else
        release(k);
    return 1;
}

static int drawOne(void)
{
    HDC dc;

    if (!win || IsIconic(win))
        return 0;
    if (backWaits) {
        drawKeyboard();
        return 1;
    }
    if (PnDraw())
        return 1;
    if (sayWaits) {
        dc = GetDC(win);
        PnLine(dc, sayX, sayY, sayW, sayH, K_LIT, K_BACK, status);
        ReleaseDC(win, dc);
        sayWaits = 0;
        return 1;
    }
    return 0;
}

#ifdef SELFTEST
#include "PITEST.H"
#endif

LONG FAR PASCAL WndProc(HWND w, unsigned m, WORD a, LONG b)
{
    PAINTSTRUCT ps;
    int n;

    switch (m) {
    case WM_CREATE:
        win = w;
        if (!PnStart(w, list, sizeof list / sizeof list[0])) {
            trouble = "Not enough memory. Close another program and try again.";
            return -1;
        }
        layout(w);
        if (!SetTimer(w, SYNTH, 55, NULL)) {
            trouble = "No Windows timer is free. Close another program and try again.";
            return -1;
        }
        showTop();
        if (!status[0])
            nameChord();
        return 0;
    case WM_COMMAND:
        choose(a);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        n = keyAt((int)LOWORD(b), (int)HIWORD(b));
        if (n < 0) {
            PnMouse(m, b);
            return 0;
        }
        stopReplay();
        SetCapture(w);
        mouseDown = 1;
        if (GetCapture() != w || !SetTimer(w, WATCH, 100, NULL)) {
            mute("The mouse is not available");
            return 0;
        }
        press(PI_MOUSE, n);
        if (!opened)
            releaseMouse();
        return 0;
    case WM_MOUSEMOVE:
        if (mouseDown) {
            n = keyAt((int)LOWORD(b), (int)HIWORD(b));
            n < 0 ? release(PI_MOUSE) : press(PI_MOUSE, n);
        } else
            PnMouse(m, b);
        return 0;
    case WM_LBUTTONUP:
        if (mouseDown) {
            releaseMouse();
            release(PI_MOUSE);
        } else
            PnMouse(m, b);
        return 0;
    case WM_CANCELMODE:
    case WM_KILLFOCUS:
        stopReplay();
        mute(NULL);
        return 0;
    case WM_ACTIVATE:
        active = a != 0;
        if (!active) {
            stopReplay();
            mute(NULL);
        }
        break;
    case WM_NCLBUTTONDOWN:
    case WM_NCRBUTTONDOWN:
    case WM_SYSCOMMAND:
    case WM_INITMENU:
    case WM_SYSKEYDOWN:
        mute(NULL);
        break;
    case WM_KEYDOWN:
    case WM_KEYUP:
        if (key(m, a, b))
            return 0;
        break;
    case WM_TIMER:
        if (a == SYNTH && opened)
            message(MODM_SYNTHUPDATE, 0L);
        if (a == SYNTH)
            runTape();
        if (a == WATCH && mouseDown && (GetCapture() != w || GetAsyncKeyState(VK_LBUTTON) >= 0))
            mute(NULL);
#ifdef SELFTEST
        if (a == SYNTH)
            testTick();
#endif
        return 0;
    case WM_PAINT:
        BeginPaint(w, &ps);
        PnMark(&ps.rcPaint);
        if (ps.rcPaint.bottom > ky && ps.rcPaint.top < ky + wh) {
            backWaits = 1;
            for (n = 0; n < PI_KEYS; n++)
                PnGet(KEYCAP(n))->dirty = 1;
        }
        if (ps.rcPaint.bottom > sayY)
            sayWaits = 1;
        EndPaint(w, &ps);
        return 0;
    case WM_QUERYENDSESSION:
        mute(NULL);
        return 1;
    case WM_ENDSESSION:
        if (a)
            mute(NULL);
        return 0;
    case WM_CLOSE:
        stopReplay();
        mute(NULL);
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        KillTimer(w, SYNTH);
        KillTimer(w, WATCH);
        releaseDriver();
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
    MSG g;
    char path[144];
    int i, n;
    OFSTRUCT of;

    (void)cmd;
    if (previous) {
        w = FindWindow("TandyMiniPiano", NULL);
        if (w) {
            ShowWindow(w, SW_RESTORE);
            BringWindowToTop(w);
        }
        return 0;
    }
    if (GetWinFlags() & WF_PMODE)
        return 2;
    instance = inst;
    pi_init(&state);
    n = GetModuleFileName(inst, path, sizeof path);
    for (i = n - 1; i >= 0 && path[i] != '\\'; --i)
        ;
    if (i < 0 || i > 125)
        return 3;
    strcpy(path + i + 1, "MIDIMAP.DRV");
    if (OpenFile(path, &of, OF_EXIST) != HFILE_ERROR)
        module = LoadLibrary(path);
    if (module >= 32) {
        midi = (MIDIPROC)GetProcAddress(module, "MIDIMESSAGE");
        debug = (DEBUGPROC)GetProcAddress(module, "DEBUGSTATE");
    }
    if (!midi)
        say("MIDIMAP.DRV is missing: copy the whole kit");
    memset(&wc, 0, sizeof wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIcon(inst, "PIANO");
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = GetStockObject(BLACK_BRUSH);
    n = GetSystemMetrics(SM_CXSCREEN);
    wc.lpszMenuName = n < 320 ? "SMALL" : "PIANO";
    wc.lpszClassName = "TandyMiniPiano";
    w = RegisterClass(&wc) ? CreateWindow("TandyMiniPiano", TITLE, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                     0, 0, n > 640 ? 640 : n, n < 320 ? 200 : 182, NULL, NULL, inst, NULL) : NULL;
    if (!w) {
        MessageBox(NULL, trouble, TITLE, MB_OK | MB_ICONEXCLAMATION);
        if (module >= 32)
            FreeLibrary(module);
        return 4;
    }
    ShowWindow(w, showHow);
    UpdateWindow(w);
    for (;;) {
        if (win && !IsIconic(win) && (backWaits || sayWaits || PnWaiting())) {
            if (!PeekMessage(&g, NULL, 0, 0, PM_REMOVE)) {
                drawOne();
                continue;
            }
            if (g.message == WM_QUIT)
                break;
        } else if (!GetMessage(&g, NULL, 0, 0))
            break;
        TranslateMessage(&g);
        DispatchMessage(&g);
    }
    releaseDriver();
#ifdef SELFTEST
    testEnd();
#endif
    if (module >= 32)
        FreeLibrary(module);
    return 0;
}
