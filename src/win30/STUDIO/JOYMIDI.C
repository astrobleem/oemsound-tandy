/* JoyMIDI for Windows 3.0 in real mode on an 8088: the joystick is the instrument.
 * Left and right choose the note, up and down the volume, the button plays.
 *
 * The joystick reader (JOYCAP.ASM, JOYCORE.C), the playing rules (JMCORE.C), the instrument driver
 * (MIDIMAP.DRV) and the speaker voice (PITCLNT.H) are those of the published JoyMIDI, unchanged.
 * This file is the window, a guided set-up that is remembered, sounds, scales, and a pad that the
 * mouse or the arrow keys and the space bar can play when there is no joystick.
 */
#define WINVER 0x0300
#include <windows.h>
#include <string.h>
#include "MIDIAPI.H"
#include "JMCORE.H"
#include "PITCLNT.H"
#include "PANEL.H"
#include "BOX.H"
#include "JOYMIDI.RH"
#define TITLE "JoyMIDI"
#define PULSE 1
#define CELL(i) (400 + (i))                     /* 0 to 12: C to C */
#define VOL(i) (440 + (i))
#define NVOL 8
#define TRAIL 6
#define WIDE 24                                 /* counts between the ends of the stick's way */

static HINSTANCE instance, module;
static HWND win;
static MIDIPROC midi;
static DEBUGPROC debug;
static PIT_CLIENT pit;
static JOY_SAMPLE sample;
static JOY_CAL cal;
static JM_STATE state;
static BYTE raw[JOY_SAMPLES];
static int pitOn, opened, active, collecting = 1, port, present, lastButton, sound, scale;
static int unsaved;                             /* a set-up that JOYMIDI.INI does not have yet */
static int hand, handX = 50, handY = 50, handKey;               /* the pad played without a joystick */
static PNCTL list[40];
static char status[64], ini[144];
static DWORD noticeTill, nextPoll, lastSample;
static int px, py, pw, ph, cell, dotW, dotH, headAt = -1, headX, headY, headHue, trails, trailX[TRAIL], trailY[TRAIL];
static int padWaits = 1, sayWaits, sayX, sayY, sayW, sayH;
static DWORD dotTick;
static int fault;                               /* the self-test makes the driver fail once */
static char *soundName[8] = {"Keys", "Organ", "Bass", "Pad", "Reed", "Lead", "Bell", "Hit"};
static char *noteName[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static char *scaleName[5] = {"All notes", "Major", "Minor", "Five", "Blues"};
static BYTE scales[5][13] = {{0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12}, {0, 0, 2, 2, 4, 5, 5, 7, 7, 9, 9, 11, 12},
    {0, 0, 2, 3, 3, 5, 5, 7, 8, 8, 10, 10, 12}, {0, 0, 2, 2, 4, 4, 4, 7, 7, 9, 9, 9, 12}, {0, 0, 0, 3, 3, 5, 6, 7, 7, 7, 10, 10, 12}};
static char *trouble = "Windows could not make the window. Close another program and try again.";
#ifdef SELFTEST
#define testing 1
#else
#define testing 0
#endif

static void show(void);

static void say(char *s)
{
    if (strcmp(status, s)) {
        strncpy(status, s, sizeof status - 1);
        sayWaits = 1;
    }
}

static void notice(char *s)                     /* stays for three seconds */
{
    say(s);
    noticeTill = GetTickCount() + 3000UL;
    if (!noticeTill)
        noticeTill = 1;
}

/* ---- the driver, as in the published JoyMIDI ------------------------------ */

static DWORD message(WORD m, DWORD v)
{
    if (fault && m == MODM_DATA) {
        fault = 0;
        return MMSYSERR_ERROR;
    }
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

static int tune(int note) { return JM_NOTE_MIN + scales[scale][note - JM_NOTE_MIN]; }

static void lost(char *why)                     /* the driver failed: nothing may stay on */
{
    releaseDriver();
    jm_init(&state);
    hand = 0;
    notice(why);
}

static void sendOutput(JM_OUT *o)
{
    unsigned i, a, n;

    if (o->count == 2 && o->msg[0].status == 0x80 && o->msg[1].status == 0x90 && tune(o->msg[0].a) == tune(o->msg[1].a))
        o->count = 0;                           /* the same note of this scale just goes on */
    for (i = 0; i < o->count && opened; i++) {
        a = o->msg[i].a;
        if (o->msg[i].status < 0xb0)
            a = tune(a);
        if (message(MODM_DATA, (DWORD)o->msg[i].status | ((DWORD)a << 8) | ((DWORD)o->msg[i].b << 16))) {
            lost("The driver stopped: start again");
            return;
        }
    }
    if (opened && pitOn) {
        n = state.sounding ? tune(state.sounding) - 12 : 0;
        if ((n ? PitClientNote(&pit, 1, n) : PitClientOff(&pit, 1)) < 0) {
            lost("The speaker was taken by another program");
            return;
        }
    }
    if (o->stopped)
        releaseDriver();
}

static void mute(char *why)
{
    JM_OUT o;

    jm_stop(&state, &o);
    sendOutput(&o);
    releaseDriver();
    if (hand && !handKey && GetCapture() == win)
        ReleaseCapture();
    hand = handKey = 0;
    if (why)
        notice(why);
    show();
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

    if (!midi) {
        notice("MIDIMAP.DRV is missing: copy the whole kit");
        return 0;
    }
    if (midi(0, MODM_GETDEVCAPS, 0L, (DWORD)(LPVOID)&caps, sizeof caps) || caps.wVoices != 3 || caps.vDriverVersion < 0x0102) {
        notice("MIDIMAP.DRV is old: copy the whole kit");
        return 0;
    }
    desc.hMidi = 0;
    desc.dwCallback = desc.dwInstance = 0L;
    r = midi(0, MODM_OPEN, (DWORD)(LPVOID)&cookie, (DWORD)(LPVOID)&desc, 0L);
    if (r) {
        notice(r == MMSYSERR_ALLOCATED ? "Another program has the sound" : "The sound driver did not open");
        return 0;
    }
    opened = 1;
    if (cookie != MIDI_COOKIE || message(MODM_SYNTHCONFIG, 3L) || !setSound()) {
        releaseDriver();
        notice("MIDIMAP.DRV did not answer: copy the whole kit");
        return 0;
    }
    if (pitOn && PitClientDiscover(&pit) < 0) {
        releaseDriver();
        notice("The speaker is not available");
        return 0;
    }
    return 1;
}

/* ---- the joystick --------------------------------------------------------- */

static int wide(void)
{
    int a = port * 2;
    return ((cal.seen >> a) & 3) == 3 && cal.high[a] - cal.low[a] >= WIDE && cal.high[a + 1] - cal.low[a + 1] >= WIDE &&
           cal.high[a] >= cal.low[a] && cal.high[a + 1] >= cal.low[a + 1];
}

/* The set-up of each stick is one line in JOYMIDI.INI: low, high and middle, sideways then up and
 * down. It is written when the program ends or the other stick is taken: a disk is too slow for a
 * moment when somebody wants to play. */
static void remember(void)
{
    char line[48], key[2];
    int a = port * 2;

    if (!unsaved)
        return;
    unsaved = 0;
    key[0] = (char)(port ? 'L' : 'R');
    key[1] = 0;
    wsprintf(line, "%u %u %u %u %u %u", cal.low[a], cal.high[a], cal.center[a], cal.low[a + 1], cal.high[a + 1], cal.center[a + 1]);
    if (!testing)
        WritePrivateProfileString("Stick", key, line, ini);
}

static void recall(void)
{
    char line[48], key[2], *s = line;
    unsigned v[6], i, a = port * 2;

    key[0] = (char)(port ? 'L' : 'R');
    key[1] = 0;
    joy_reset(&cal);
    collecting = 1;
    if (testing || !GetPrivateProfileString("Stick", key, "", line, sizeof line, ini))
        return;
    for (i = 0; i < 6; i++) {
        while (*s == ' ')
            s++;
        if (*s < '0' || *s > '9')
            return;
        for (v[i] = 0; *s >= '0' && *s <= '9'; s++)
            v[i] = v[i] * 10 + *s - '0';
        if (v[i] >= JOY_TIMEOUT)
            return;
    }
    if (v[2] < v[0] + 8 || v[1] < v[2] + 8 || v[5] < v[3] + 8 || v[4] < v[5] + 8)
        return;
    for (i = 0; i < 2; i++) {
        cal.low[a + i] = v[i * 3];
        cal.high[a + i] = v[i * 3 + 1];
        cal.center[a + i] = v[i * 3 + 2];
    }
    cal.seen = cal.centered = (BYTE)(3 << a);
    collecting = 0;
}

static void setUp(void)
{
    mute(NULL);
    joy_reset(&cal);
    collecting = 1;
    noticeTill = nextPoll = 0;
}

static void read(void)
{
    if (!testing) {
        joy_capture(raw);
        lastSample = GetTickCount();
    }
    joy_decode(raw, JOY_SAMPLES, &sample);
    present = ((sample.timed >> (port * 2)) & 3) == 3;
}

static void arm(void);
static void center(void)
{
    int x, y;

    joy_center(&cal, &sample);
    if (jm_ready(&cal, &sample, (unsigned)port, &x, &y)) {
        collecting = 0;
        unsaved = 1;
        arm();
    } else
        notice("Not yet: push the stick around its edge once more");
}

static void arm(void)
{
    int x, y;

    if (state.armed) {
        mute("Muted");
        return;
    }
    if (collecting) {
        notice(present ? "Set the stick up first: S" : "No joystick: Space or the mouse plays");
        return;
    }
    if (!acquireDriver())
        return;
    read();                                     /* the driver took its time: look again */
    if (!jm_ready(&cal, &sample, (unsigned)port, &x, &y)) {
        releaseDriver();
        notice("The stick does not answer: is it plugged in?");
        return;
    }
    jm_arm(&state, x, y, lastSample);
    noticeTill = 0;
    show();
}

static void run(int valid, int x, int y, unsigned buttons, DWORD now)
{
    JM_OUT o;

    jm_tick(&state, valid, x, y, buttons, now, &o);
    sendOutput(&o);
    if (o.stopped) {
        hand = handKey = 0;
        notice(valid && (buttons & 2) ? "Muted by the second button" : "Muted: the stick did not answer");
    }
}

/* one reading, fresh in raw[] */
static void process(DWORD now)
{
    int x = 0, y = 0, valid, button;

    joy_decode(raw, JOY_SAMPLES, &sample);
    lastSample = now;
    button = (sample.buttons >> (port * 2)) & 3;
    present = ((sample.timed >> (port * 2)) & 3) == 3;
    if (collecting && !state.armed)
        joy_track(&cal, &sample);
    if (hand)
        return;
    valid = jm_ready(&cal, &sample, (unsigned)port, &x, &y);
    if (state.armed)
        run(valid, x, y, (unsigned)button, now);
    else if (collecting && present && wide() && (button & 1) && !(lastButton & 1))
        center();
    lastButton = button;
}

/* ---- the pad without a joystick ------------------------------------------- */

static void handDown(void)
{
    DWORD now = GetTickCount();

    if (hand)
        return;
    if (state.armed)
        mute(NULL);
    if (!acquireDriver()) {
        handKey = 0;
        return;
    }
    hand = 1;
    noticeTill = 0;
    jm_arm(&state, handX, handY, now);
    run(1, handX, handY, 0, now);               /* the button was up, then down for two readings */
    run(1, handX, handY, 1, now);
    run(1, handX, handY, 1, now);
    show();
}

static void handMove(int x, int y)
{
    handX = x < 0 ? 0 : x > 100 ? 100 : x;
    handY = y < 0 ? 0 : y > 100 ? 100 : y;
    show();
}

/* ---- the picture ---------------------------------------------------------- */

static int hue(int note) { return K_L1 + (note * 3) % (pnColors >= 16 ? 5 : 4); }

static void where(int *x, int *y)               /* the place of the dot, 0 to 100 */
{
    int a = port * 2;

    if (state.armed) {
        *x = state.x;
        *y = state.y;
    } else if (!present || !jm_ready(&cal, &sample, (unsigned)port, x, y)) {
        *x = handX;
        *y = handY;
        if (present && wide()) {                /* set-up: follow the stick between the ends found so far */
            *x = (int)((sample.axis[a] - cal.low[a]) * 100L / (cal.high[a] - cal.low[a]));
            *y = (int)((sample.axis[a + 1] - cal.low[a + 1]) * 100L / (cal.high[a + 1] - cal.low[a + 1]));
        }
    }
}

static void show(void)
{
    char s[16];
    int i, x, y, note, lit, black;
    static BYTE isBlack[13] = {0, 1, 0, 1, 0, 0, 1, 0, 1, 0, 1, 0, 0};

    if (!win)
        return;
    where(&x, &y);
    note = state.armed ? state.note : JM_NOTE_MIN + (x < 0 ? 0 : x > 100 ? 100 : x) * 13 / 101;
    note = tune(note);
    for (i = 0; i < 13; i++) {
        lit = state.sounding && note == (int)(JM_NOTE_MIN + i);
        black = isBlack[i];
        if ((int)scales[scale][i] != i)              /* not in this scale */
            PnSet(CELL(i), "", S_DOT, K_SOFT, K_BACK);
        else
            PnSet(CELL(i), noteName[i % 12], S_PAD | S_MINI, lit || !black || pnColors < 16 ? K_BACK : K_TEXT,
                  lit ? hue(note) : black && pnColors >= 16 ? K_WELL : K_TEXT);
        if (lit && pnColors < 4)
            PnSet(CELL(i), NULL, S_KEY | S_MINI, K_TEXT, K_BACK);
    }
    wsprintf(s, "%s%d", (LPSTR)noteName[note % 12], note / 12 - 1);
    PnSet(IDC_NOTE, s, state.sounding ? S_PAD : S_LABEL, state.sounding ? K_BACK : K_SOFT, state.sounding ? hue(note) : K_WELL);
    lit = state.sounding ? (state.velocity - 8) / 14 + 1 : 0;
    for (i = 0; i < NVOL; i++)
        PnSet(VOL(i), NULL, i < lit ? S_BAR : S_DOT, i < lit ? (i > 6 ? K_HOT : i > 4 ? K_WARN : K_LIT) : K_SOFT, i < lit ? (i > 6 ? K_HOT : i > 4 ? K_WARN : K_LIT) : K_BACK);
    PnSet(IDM_START, state.armed && !hand ? "\2Mute" : "\1Start", -1, state.armed && !hand ? K_BACK : K_LIT, state.armed && !hand ? K_LIT : K_BACK);
    PnSet(IDM_SETUP, NULL, -1, collecting && present ? K_BACK : K_TEXT, collecting && present ? K_WARN : K_BACK);
    PnSet(IDM_PORT, port ? "Stick L" : "Stick R", -1, -1, -1);
    PnSet(IDM_SPEAKER, NULL, -1, pitOn ? K_BACK : K_SOFT, pitOn ? K_L5 : K_BACK);
    PnSet(IDC_SOUND, soundName[sound], -1, -1, -1);
    PnSet(IDC_SCALE, scaleName[scale], -1, -1, -1);
    if (noticeTill && (long)(GetTickCount() - noticeTill) < 0)
        return;
    noticeTill = 0;
    if (hand)
        say("Move: other notes. Let go: silence");
    else if (state.armed)
        say(state.releaseGate ? "Let go of the button first" : "Hold the button and move the stick");
    else if (!present)
        say("No joystick: Space or the mouse plays");
    else if (!collecting)
        say("Ready: Enter starts the stick");
    else
        say(wide() ? "2. Let it spring back, press its button" : "1. Push the stick all around its edge");
}

static void look(void)                          /* on every tick: show only what really changed */
{
    static int old[6];
    int now[6], x, y;

    where(&x, &y);
    now[0] = state.armed ? state.note : x;
    now[1] = state.sounding;
    now[2] = state.velocity;
    now[3] = state.armed + state.releaseGate * 2;
    now[4] = present + collecting * 2;
    now[5] = collecting && wide();
    if (memcmp(old, now, sizeof now) || (noticeTill && (long)(GetTickCount() - noticeTill) >= 0)) {
        memcpy(old, now, sizeof now);
        show();
    }
}

static void clean(HDC dc, int x, int y, int w, int h)   /* empty pad: black, with a line between the notes */
{
    int i, at;

    PnFill(dc, x, y, w, h, K_BACK);
    if (pnColors >= 16)
        for (i = 1; i < 13; i++) {
            at = px + i * cell - 1;
            if (at >= x && at < x + w)
                PnFill(dc, at, y, 1, h, K_WELL);
        }
}

static void drawPad(HDC dc)
{
    PnFrame(dc, px - 1, py - 1, pw + 2, ph + 2, K_SOFT);
    clean(dc, px, py, pw, ph);
    headAt = -1;
    trails = 0;
    padWaits = 0;
}

/* The dot leaves a short trail. Three small fills for a step, never the whole pad. */
static int drawDot(void)
{
    int x, y, h, i;
    DWORD now = GetTickCount();
    HDC dc;

    where(&x, &y);
    x = px + (int)((long)(x < 0 ? 0 : x > 100 ? 100 : x) * (pw - dotW) / 100);
    y = py + (int)((long)(y < 0 ? 0 : y > 100 ? 100 : y) * (ph - dotH) / 100);
    h = state.sounding ? hue(tune(state.sounding)) : K_TEXT;
    if (headAt >= 0 && x == headX && y == headY && h == headHue && !trails)
        return 0;
    if (now - dotTick < 90UL)
        return 0;
    dotTick = now;
    dc = GetDC(win);
    if (padWaits)
        drawPad(dc);
    if (trails && (trails == TRAIL || (x == headX && y == headY))) {
        clean(dc, trailX[0], trailY[0], dotW, dotH);
        for (i = 1; i < trails; i++) {
            trailX[i - 1] = trailX[i];
            trailY[i - 1] = trailY[i];
        }
        trails--;
    }
    if (headAt >= 0 && (x != headX || y != headY)) {
        clean(dc, headX, headY, dotW, dotH);
        PnFill(dc, headX + dotW / 3, headY + dotH / 3, dotW / 3, dotH / 3, headHue == K_TEXT ? K_SOFT : headHue);
        trailX[trails] = headX;
        trailY[trails++] = headY;
    }
    PnFill(dc, x, y, dotW, dotH, h);
    ReleaseDC(win, dc);
    headX = x;
    headY = y;
    headHue = h;
    headAt = 0;
    return 1;
}

static int drawOne(void)                        /* 0: nothing left to draw */
{
    HDC dc;

    if (!win || IsIconic(win))
        return 0;
    if (padWaits) {
        dc = GetDC(win);
        drawPad(dc);
        ReleaseDC(win, dc);
        return 1;
    }
    if (drawDot() || PnDraw())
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

static void layout(HWND w)
{
    RECT r;
    int u = pnX > 1 ? 2 : 1, small = !pnX, h = 15, i, cw, x, y;

    GetClientRect(w, &r);
    cw = r.right;
    sayH = 13;
    sayX = small ? 1 : 2 * u;
    sayW = cw - 2 * sayX;
    sayY = r.bottom - sayH;
    if (!small) {
        PnAdd(IDM_START, 2 * u, 2, 56 * u, h, S_KEY, K_LIT, K_BACK, "", F_BUTTON);
        PnAdd(IDM_SETUP, 62 * u, 2, 50 * u, h, S_KEY, K_TEXT, K_BACK, "Set up", F_BUTTON);
        PnAdd(IDM_PORT, 116 * u, 2, 56 * u, h, S_KEY, K_SOFT, K_BACK, "", F_BUTTON);
        PnAdd(IDM_SPEAKER, 176 * u, 2, 46 * u, h, S_KEY, K_SOFT, K_BACK, "\5PIT", F_BUTTON);
        cell = 17 * u;
        px = 3 * u;
        py = 21;
        ph = sayY - 16 - py - 2;
        x = 232 * u;
        y = 21;
        PnAdd(IDC_NOTE, x, y, cw - x - 2 * u, 26, S_LABEL | S_FIXED, K_SOFT, K_WELL, "", 0);
        y += 30;
        i = (cw - x - 2 * u) / NVOL;
        for (cw = 0; cw < NVOL; cw++)
            PnAdd(VOL(cw), x + cw * i, y, i - 2 * u, 10, S_DOT, K_SOFT, K_BACK, "", 0);
        cw = r.right;
        y += 16;
        PnAdd(IDC_SOUND, x, y, cw - x - 2 * u, 15, S_KEY, K_L1, K_BACK, "", F_BUTTON);
        y += 19;
        PnAdd(IDC_SCALE, x, y, cw - x - 2 * u, 15, S_KEY, K_L3, K_BACK, "", F_BUTTON);
    } else {
        PnAdd(IDM_START, 1, 2, 46, h, S_KEY, K_LIT, K_BACK, "", F_BUTTON);
        PnAdd(IDM_SETUP, 49, 2, 40, h, S_KEY, K_TEXT, K_BACK, "Set up", F_BUTTON);
        PnAdd(IDM_PORT, 91, 2, 38, h, S_KEY | S_MINI, K_SOFT, K_BACK, "", F_BUTTON);
        PnAdd(IDM_SPEAKER, 131, 2, cw - 132, h, S_KEY | S_MINI, K_SOFT, K_BACK, "PIT", F_BUTTON);
        PnAdd(IDC_NOTE, 1, 20, 28, 14, S_LABEL | S_FIXED, K_SOFT, K_WELL, "", 0);
        for (i = 0; i < NVOL; i++)
            PnAdd(VOL(i), 31 + i * 4, 20, 3, 14, S_DOT, K_SOFT, K_BACK, "", 0);
        PnAdd(IDC_SOUND, 65, 20, 40, 14, S_KEY | S_MINI, K_L1, K_BACK, "", F_BUTTON);
        PnAdd(IDC_SCALE, 107, 20, cw - 108, 14, S_KEY | S_MINI, K_L3, K_BACK, "", F_BUTTON);
        cell = 12;
        px = 1;
        py = 38;
        ph = sayY - 16 - py - 2;
    }
    pw = 13 * cell;
    dotW = small ? 6 : 9 * u;
    dotH = 9;
    for (i = 0; i < 13; i++)
        PnAdd(CELL(i), px + i * cell, py + ph + 3, cell - u, 12, S_PAD | S_MINI, K_BACK, K_TEXT, "", 0);
}

/* ---- commands ------------------------------------------------------------- */

static void choose(int id)
{
    if (id >= IDM_SCALE && id < IDM_SCALE + 5) {
        mute(NULL);
        scale = id - IDM_SCALE;
        show();
        return;
    }
    switch (id) {
    case IDM_START: arm(); break;
    case IDM_SETUP: setUp(); show(); break;
    case IDM_PORT:
        mute(NULL);
        remember();
        port = !port;
        lastButton = 0;
        nextPoll = 0;
        recall();
        show();
        break;
    case IDM_SPEAKER:
        mute(NULL);
        if (pitOn)
            pitOn = 0;
        else if (debug && PitClientDiscover(&pit) == 0)
            pitOn = 1;
        notice(pitOn ? "The speaker plays an octave lower" : debug ? "The speaker is off" : "This sound driver has no speaker voice");
        show();
        break;
    case IDC_SOUND:
    case IDM_SOUND:
        sound = (sound + 1) & 7;
        if (opened)
            setSound();
        show();
        break;
    case IDC_SCALE:
        choose(IDM_SCALE + (scale + 1) % 5);
        break;
    case IDM_MUTE: mute("Muted"); break;
    case IDM_KEYS:
    case IDM_ABOUT:
        mute(NULL);
        box(instance, win, id == IDM_KEYS ? "Stick: Enter starts, S sets it up,\nJ takes the other one, button 2 mutes\nNo stick: arrows move the dot,\nhold Space to play\n"
                                            "F6 sound, F7 scale, F3 speaker\nEsc: silence" :
            "JoyMIDI\nSideways the note, up is louder,\nthe button plays\n\nThe stick is read 18 times a second", TITLE, BOX_OK);
        SetFocus(win);
        break;
    case IDM_EXIT: PostMessage(win, WM_CLOSE, 0, 0L); break;
    }
}

static int key(WORD a, LONG b)
{
    int again = (b & 0x40000000L) != 0;

    switch (a) {
    case VK_RETURN: if (!again) choose(IDM_START); return 1;
    case VK_ESCAPE: choose(IDM_MUTE); return 1;
    case VK_SPACE:
        if (!again && !hand) {
            handKey = 1;
            handDown();
        }
        return 1;
    case VK_LEFT:   handMove(handX - 8, handY); return 1;
    case VK_RIGHT:  handMove(handX + 8, handY); return 1;
    case VK_UP:     handMove(handX, handY - 10); return 1;
    case VK_DOWN:   handMove(handX, handY + 10); return 1;
    case VK_F1:     choose(IDM_KEYS); return 1;
    case VK_F3:     if (!again) choose(IDM_SPEAKER); return 1;
    case VK_F6:     choose(IDM_SOUND); return 1;
    case VK_F7:     choose(IDC_SCALE); return 1;
    case 'S':       if (!again) choose(IDM_SETUP); return 1;
    case 'J':       if (!again) choose(IDM_PORT); return 1;
    case 'C':       if (!again && collecting) center(); return 1;
    }
    return 0;
}

static void padMouse(int x, int y)
{
    handMove((int)((long)(x - px - dotW / 2) * 100 / (pw - dotW)), (int)((long)(y - py - dotH / 2) * 100 / (ph - dotH)));
}

#ifdef SELFTEST
#include "JMTEST.H"
#endif

LONG FAR PASCAL WndProc(HWND w, unsigned m, WORD a, LONG b)
{
    PAINTSTRUCT ps;
    int x = (int)LOWORD(b), y = (int)HIWORD(b);
    DWORD now;

    switch (m) {
    case WM_CREATE:
        win = w;
        if (!PnStart(w, list, sizeof list / sizeof list[0])) {
            trouble = "Not enough memory. Close another program and try again.";
            return -1;
        }
        layout(w);
        if (!SetTimer(w, PULSE, 55, NULL)) {
            trouble = "No Windows timer is free. Close another program and try again.";
            return -1;
        }
        show();
        return 0;
    case WM_COMMAND:
        choose(a);
        return 0;
    case WM_INITMENUPOPUP:
        CheckMenuItem((HMENU)a, IDM_SPEAKER, pitOn ? MF_CHECKED : MF_UNCHECKED);
        for (x = 0; x < 5; x++)
            CheckMenuItem((HMENU)a, IDM_SCALE + x, x == scale ? MF_CHECKED : MF_UNCHECKED);
        break;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        if (x >= px && x < px + pw && y >= py && y < py + ph) {
            padMouse(x, y);
            handDown();
            if (hand)
                SetCapture(w);
        } else
            PnMouse(m, b);
        return 0;
    case WM_MOUSEMOVE:
        if (hand && !handKey)
            padMouse(x, y);
        else
            PnMouse(m, b);
        return 0;
    case WM_LBUTTONUP:
        if (hand && !handKey) {
            mute(NULL);
            noticeTill = 0;
        } else
            PnMouse(m, b);
        return 0;
    case WM_KEYDOWN:
        if (key(a, b))
            return 0;
        break;
    case WM_KEYUP:
        if (a == VK_SPACE && handKey)
            mute(NULL);
        return 0;
    case WM_CANCELMODE:
    case WM_KILLFOCUS:
        mute(NULL);
        return 0;
    case WM_ACTIVATE:
        active = a != 0;
        if (!active)
            mute(NULL);
        break;
    case WM_ACTIVATEAPP:
        if (!a)
            mute(NULL);
        break;
    case WM_TIMER:
        if (opened)
            message(MODM_SYNTHUPDATE, 0L);
        now = GetTickCount();
        if (hand)
            run(1, handX, handY, 1, now);
        else if (active && !testing && !IsIconic(w) && (long)(now - nextPoll) >= 0) {
            joy_capture(raw);
            process(now);
            nextPoll = present || state.armed ? now : now + 1000UL;     /* nothing plugged in: look once a second */
        }
        look();
#ifdef SELFTEST
        testTick();
#endif
        return 0;
    case WM_PAINT:
        BeginPaint(w, &ps);
        PnMark(&ps.rcPaint);
        if (ps.rcPaint.bottom > py - 1 && ps.rcPaint.top <= py + ph && ps.rcPaint.left <= px + pw)
            padWaits = 1;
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
        mute(NULL);
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        KillTimer(w, PULSE);
        releaseDriver();
        remember();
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
        w = FindWindow("TandyJoyMIDI", NULL);
        if (w) {
            ShowWindow(w, SW_RESTORE);
            BringWindowToTop(w);
        }
        return 0;
    }
    if (GetWinFlags() & WF_PMODE)
        return 2;
    instance = inst;
    jm_init(&state);
    joy_decode(raw, 0, &sample);
    n = GetModuleFileName(inst, path, sizeof path);
    for (i = n - 1; i >= 0 && path[i] != '\\'; --i)
        ;
    if (i < 0 || i > 125)
        return 3;
    path[i + 1] = 0;
    strcpy(ini, path);
    strcat(ini, "JOYMIDI.INI");
    recall();
    strcat(path, "MIDIMAP.DRV");
    if (OpenFile(path, &of, OF_EXIST) != HFILE_ERROR)
        module = LoadLibrary(path);
    if (module >= 32) {
        midi = (MIDIPROC)GetProcAddress(module, "MIDIMESSAGE");
        debug = (DEBUGPROC)GetProcAddress(module, "DEBUGSTATE");
    }
    if (!midi)
        notice("MIDIMAP.DRV is missing: copy the whole kit");
    memset(&wc, 0, sizeof wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIcon(inst, "JOY");
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = GetStockObject(BLACK_BRUSH);
    wc.lpszMenuName = "JOY";
    wc.lpszClassName = "TandyJoyMIDI";
    n = GetSystemMetrics(SM_CXSCREEN);
    w = RegisterClass(&wc) ? CreateWindow("TandyJoyMIDI", TITLE, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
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
        if (win && !IsIconic(win)) {
            if (!PeekMessage(&g, NULL, 0, 0, PM_REMOVE)) {
                if (!drawOne())
                    WaitMessage();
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
