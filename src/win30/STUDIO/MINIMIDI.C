/* MiniMIDI for Windows 3.0 in real mode on an 8088: a MIDI file on three tones, noise and speaker.
 *
 * The file reader (SMF.C) and the instrument driver (MIDIMAP.DRV) are those of the published
 * MiniMIDI, unchanged. This file is the window: a lamp for every channel that also switches it off,
 * what each voice of the chip plays, pause, moving about in the song, and notes that are too low or
 * too high for the chip moved by octaves instead of dropped.
 */
#define WINVER 0x0300
#include <windows.h>
#include <string.h>
#include "MIDIAPI.H"
#include "SMF.H"
#include "PANEL.H"
#include "BOX.H"
#include "FILEBOX.H"
#include "MINIMIDI.RH"
#define TITLE "MiniMIDI"
#define PULSE 1
#define CHAN(i) (400 + (i))
#define VOICE(i) (430 + (i))
#define LOWEST 45
#define HIGHEST 96

static HINSTANCE instance, module;
static HWND win;
static MIDIPROC midi;
static DEBUGPROC debug;
static HGLOBAL fileMem;
static BYTE FAR *fileBytes;
static int opened, playing, paused, pending, pitOn, again, fold = 1, loaded;
static DWORD startTick, position, duration, lampTick;
static SMF_EVENT event;
static unsigned sent, skipped, finished;
static BYTE used[16], muted[16], lit[16], flash[16];
static PNCTL list[36];
static char file[144], appdir[144], status[80];
static int sayWaits, sayX, sayY, sayW, sayH, barX, barY, barW, barH, barDrawn = -1;
static char *noteName[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
static char *voiceName[5] = {"Tone 1", "Tone 2", "Tone 3", "Noise", "Speaker"};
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

/* ---- the driver, as in the published MiniMIDI ----------------------------- */

static DWORD message(WORD m, DWORD v)
{
    return midi ? midi(0, m, MIDI_COOKIE, v, 0L) : MMSYSERR_ERROR;
}

static void releaseDriver(void)
{
    if (opened) {
        message(MODM_RESET, 0L);
        message(MODM_CLOSE, 0L);
        opened = 0;
    }
    memset(lit, 0, sizeof lit);
    memset(flash, 0, sizeof flash);
}

static int acquireDriver(void)
{
    TOPEN desc;
    DWORD cookie = 0, r;
    TCAPS caps;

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
    if (cookie != MIDI_COOKIE || message(MODM_SYNTHCONFIG, 3L)) {
        releaseDriver();
        say("MIDIMAP.DRV did not answer: copy the whole kit");
        return 0;
    }
    if (pitOn && midi(0, TANDY_PIT_CONFIG, MIDI_COOKIE, 1L, 1L)) {
        releaseDriver();
        say("The speaker is not available");
        return 0;
    }
    return 1;
}

static void quiet(int c)                        /* all notes of one channel off */
{
    if (opened)
        message(MODM_DATA, 0xb0L | c | (123L << 8));
    lit[c] = flash[c] = 0;
}

/* ---- the file ------------------------------------------------------------- */

static void freeFile(void)
{
    smf_close();
    if (fileMem) {
        if (fileBytes)
            GlobalUnlock(fileMem);
        GlobalFree(fileMem);
    }
    fileBytes = NULL;
    fileMem = 0;
    loaded = 0;
}

static int load(void)
{
    HFILE f = _lopen(file, OF_READ | OF_SHARE_DENY_WRITE);
    LONG length;
    unsigned n;
    HCURSOR was;
    char s[80];

    freeFile();
    if (f == HFILE_ERROR) {
        say("Cannot open that file");
        return 0;
    }
    length = _llseek(f, 0L, 2);
    _llseek(f, 0L, 0);
    if (length < 14L || length > 32768L) {
        _lclose(f);
        say(length < 14L ? "That is not a MIDI file" : "Too long: 32 KB is the limit. Winamp plays it");
        return 0;
    }
    fileMem = GlobalAlloc(GMEM_MOVEABLE, length);
    fileBytes = fileMem ? (BYTE FAR *)GlobalLock(fileMem) : NULL;
    if (!fileBytes) {
        _lclose(f);
        freeFile();
        say("Not enough memory for this file");
        return 0;
    }
    n = _lread(f, (LPSTR)fileBytes, (unsigned)length);
    _lclose(f);
    if (n != (unsigned)length) {
        freeFile();
        say("The disk could not read the file");
        return 0;
    }
    was = SetCursor(LoadCursor(NULL, IDC_WAIT));
    n = smf_open(fileBytes, n);
    SetCursor(was);
    if (!n) {
        wsprintf(s, "Not playable: %s", (LPSTR)smf_error());
        say(s);
        freeFile();
        return 0;
    }
    duration = smf_duration_ms();
    loaded = 1;
    memset(used, 0, sizeof used);
    return 1;
}

/* ---- playing -------------------------------------------------------------- */

static void finish(char *why)
{
    playing = paused = pending = 0;
    releaseDriver();
    position = 0;
    say(why);
    show();
}

static int shift(int note)                      /* the same note in an octave that the chip has */
{
    while (note < LOWEST)
        note += 12;
    while (note > HIGHEST)
        note -= 12;
    return note;
}

static int emit(int silent)                     /* silent: only what later notes depend on */
{
    int s = event.status & 0xf0, c = event.status & 15, a = event.data1;

    if (s == 0x90 && !event.data2)
        s = 0x80;
    if (s != 0xc0 && silent)
        return 1;
    if (s == 0x90 && c == 9 && (a < 35 || a > 81)) {
        skipped++;
        return 1;
    }
    if ((s == 0x90 || s == 0x80) && c != 9 && (a < LOWEST || a > HIGHEST)) {
        if (!fold) {
            skipped += s == 0x90;
            return 1;
        }
        a = shift(a);
    }
    if (s != 0x80 && s != 0x90 && s != 0xc0 && !(s == 0xb0 && (a == 120 || a == 123))) {
        skipped++;
        return 1;
    }
    if (s == 0x90) {
        used[c] = 1;
        if (muted[c])
            return 1;
        lit[c]++;
        flash[c] = 1;
    }
    if (s == 0x80 && lit[c])
        lit[c]--;
    if (s == 0xb0)
        lit[c] = 0;
    if (message(MODM_DATA, (DWORD)(s | c) | ((DWORD)a << 8) | ((DWORD)event.data2 << 16))) {
        finish("The sound driver stopped");
        return 0;
    }
    sent++;
    return 1;
}

static int more(void)
{
    pending = smf_next(&event);
    if (pending < 0) {
        finish("The file is damaged");
        return 0;
    }
    return 1;
}

static int rewindSong(void)                     /* to the first event, with the instruments of a new start */
{
    int c;

    for (c = 0; c < 16; c++)
        if (message(MODM_DATA, 0xc0L | c)) {
            finish("The sound driver stopped");
            return 0;
        }
    smf_rewind();
    return more();
}

static void pump(DWORD now)
{
    int count = 0;
    DWORD elapsed;

    if (!playing || paused)
        return;
    elapsed = now - startTick;
    position = elapsed < duration ? elapsed : duration;
    if (pending && elapsed >= event.ms && elapsed - event.ms > 1000UL) {
        finish("Windows was too busy: sound released");
        return;
    }
    while (pending && elapsed >= event.ms && count < 64) {
        if (!emit(0) || !more())
            return;
        ++count;
        elapsed = GetTickCount() - startTick;
    }
    if (!pending && elapsed >= duration) {
        finished++;
        if (again) {
            if (!rewindSong())
                return;
            startTick = GetTickCount();
            barDrawn = -1;
        } else {
            finish("Finished");
            return;
        }
    }
    if (now - lampTick >= 110UL) {
        lampTick = now;
        show();
    }
}

static void play(void)
{
    char s[80];

    if (playing) {                              /* pause, or go on */
        paused = !paused;
        if (paused) {
            int c;
            position = GetTickCount() - startTick;
            for (c = 0; c < 16; c++)
                quiet(c);
            say("Pause");
        } else {
            startTick = GetTickCount() - position;
            say("Playing");
        }
        show();
        return;
    }
    if (!loaded) {
        say("Reading the file");
        show();
        while (PnDraw())
            ;
    }
    if (loaded ? !smf_rewind() : !load()) {
        show();
        return;
    }
    if (!acquireDriver() || !more())
        return;
    sent = skipped = 0;
    position = 0;
    barDrawn = -1;
    playing = 1;
    paused = 0;
    wsprintf(s, "Playing %u events, %u tracks", smf_event_count(), smf_track_count());
    say(s);
    show();
    while (PnDraw())                            /* finish the drawing before the clock starts */
        ;
    startTick = lampTick = GetTickCount();
    pump(startTick);
}

static void stop(void)
{
    if (playing)
        finish("Stopped");
    else
        say("Ready");
}

/* Go to a place in the song: read on without a sound, only the instruments change. */
static void seek(DWORD to)
{
    int c;
    HCURSOR was;

    if (!playing)
        return;
    if (to > duration)
        to = duration;
    for (c = 0; c < 16; c++)
        quiet(c);
    was = SetCursor(LoadCursor(NULL, IDC_WAIT));
    if (to < position)
        rewindSong();
    while (playing && pending && event.ms < to)
        if (!emit(1) || !more())
            break;
    SetCursor(was);
    if (!playing)
        return;
    position = to;
    startTick = GetTickCount() - to;
    barDrawn = -1;
    show();
}

static void channel(int c, int only)            /* switch one channel, or hear it alone */
{
    int i, alone = !muted[c];

    if (only) {
        for (i = 0; i < 16; i++)
            if (i != c && !muted[i])
                alone = 0;
        for (i = 0; i < 16; i++)
            muted[i] = (BYTE)(!alone && i != c);        /* the same again: everything back */
    } else
        muted[c] = (BYTE)!muted[c];
    for (i = 0; i < 16; i++)
        if (muted[i] && lit[i])
            quiet(i);
    show();
}

/* ---- files and commands --------------------------------------------------- */

static char *leaf(char *path)
{
    char *s = strrchr(path, '\\');
    return s ? s + 1 : path;
}

static void openFile(char *path)
{
    if (playing)
        finish("Stopped");
    freeFile();
    strcpy(file, path);
    memset(used, 0, sizeof used);
    memset(muted, 0, sizeof muted);
    duration = position = 0;
    barDrawn = -1;
    say("Space plays it");
    show();
}

static void choose(int id)
{
    char path[144];

    if (id >= CHAN(0) && id < CHAN(16)) {
        channel(id - CHAN(0), 0);
        return;
    }
    switch (id) {
    case IDM_PLAY: play(); break;
    case IDM_STOP: stop(); break;
    case IDM_BACK: seek(position > 10000UL ? position - 10000UL : 0L); break;
    case IDM_AHEAD: seek(position + 10000UL); break;
    case IDM_AGAIN: again = !again; show(); break;
    case IDM_FOLD:
        fold = !fold;
        if (playing) {
            int c;
            for (c = 0; c < 16; c++)
                quiet(c);
        }
        say(fold ? "Notes too low or high move by octaves" : "Notes too low or high are left out");
        show();
        break;
    case IDM_ALL:
        memset(muted, 0, sizeof muted);
        show();
        break;
    case IDM_SPEAKER:
        if (playing)
            finish("Stopped");
        pitOn = !pitOn;
        say(pitOn ? "Channel 16 plays on the PC speaker" : "The speaker is off");
        show();
        break;
    case IDM_OPEN:
        strcpy(path, file);
        if (fileBox(instance, win, "Open MIDI file", "MID", path, 0))
            openFile(path);
        SetFocus(win);
        break;
    case IDM_KEYS:
    case IDM_ABOUT:
        box(instance, win, id == IDM_KEYS ? "Space: play or pause, Esc: stop\nLeft and Right: 10 seconds, or click the bar\n1 to 9 and 0, or a click: channel on or off\n"
                                            "Right click: hear one channel alone\nR repeat, O octaves, A all channels, F3 speaker" :
            "MiniMIDI\nA MIDI file on three tones, noise\nand the PC speaker (channel 16)\n\nUp to 32 KB and 16 tracks", TITLE, BOX_OK);
        SetFocus(win);
        break;
    case IDM_EXIT: PostMessage(win, WM_CLOSE, 0, 0L); break;
    }
}

/* ---- the picture ---------------------------------------------------------- */

static void toggle(int id, int on)
{
    PnSet(id, NULL, -1, on ? K_BACK : K_SOFT, on ? K_L1 : K_BACK);
}

static void show(void)
{
    char s[24];
    int i, n, on, hue, voices;
    DWORD t = position / 1000UL;

    if (!win)
        return;
    PnSet(IDM_PLAY, playing && !paused ? "\3Pause" : "\1Play", -1, playing && !paused ? K_BACK : K_LIT, playing && !paused ? K_LIT : K_BACK);
    PnSet(IDC_NAME, leaf(file), -1, -1, -1);
    wsprintf(s, "%lu:%02lu", t / 60, t % 60);
    PnSet(IDC_TIME, s, -1, -1, -1);
    toggle(IDM_SPEAKER, pitOn);
    toggle(IDM_AGAIN, again);
    toggle(IDM_FOLD, fold);
    for (i = 0; i < 16; i++) {
        hue = K_L1 + i % (pnColors >= 16 ? 5 : 4);
        on = lit[i] || flash[i];
        flash[i] = 0;
        if (muted[i])
            PnSet(CHAN(i), NULL, S_DOT, K_SOFT, K_BACK);
        else
            PnSet(CHAN(i), NULL, (on ? S_PAD : S_KEY) | S_FIXED, on ? K_BACK : used[i] ? hue : pnColors >= 16 ? K_WELL : K_SOFT, on ? hue : K_BACK);
    }
    voices = opened && debug ? (int)debug(0) : 0;
    for (i = 0; i < 5; i++) {
        n = voices & (1 << i) ? (int)debug(i < 3 ? 4 + i : i == 3 ? 7 : 20) : 0;
        if (!n)
            PnSet(VOICE(i), voiceName[i], S_LABEL, i == 4 && !pitOn && pnColors >= 16 ? K_WELL : K_SOFT, K_BACK);
        else {
            if (i == 3)
                strcpy(s, n <= 36 ? "Kick" : n == 42 || n == 44 || n == 46 ? "Hat" : n >= 49 ? "Crash" : "Snare");
            else
                wsprintf(s, "%s%d", (LPSTR)noteName[n % 12], n / 12 - 1);
            PnSet(VOICE(i), s, S_LABEL, K_TEXT, pnColors >= 16 ? K_WELL : K_BACK);
        }
    }
}

static int drawBar(void)
{
    int want = duration ? (int)(position * barW / duration) : 0;
    HDC dc;

    if (want == barDrawn)
        return 0;
    dc = GetDC(win);
    if (barDrawn < 0 || want < barDrawn) {
        PnFrame(dc, barX - 1, barY - 1, barW + 2, barH + 2, K_SOFT);
        PnFill(dc, barX, barY, barW, barH, K_BACK);
        barDrawn = 0;
    }
    if (want > barDrawn)
        PnFill(dc, barX + barDrawn, barY, want - barDrawn, barH, K_LIT);
    ReleaseDC(win, dc);
    barDrawn = want;
    return 1;
}

static int drawOne(void)
{
    static BYTE turn;
    HDC dc;

    if (!win || IsIconic(win))
        return 0;
    if (++turn & 7 && PnDraw())                 /* on a slow machine the lamps never rest: every */
        return 1;                               /* eighth turn is for the bar and the text */
    if (sayWaits) {
        dc = GetDC(win);
        PnLine(dc, sayX, sayY, sayW, sayH, K_LIT, K_BACK, status);
        ReleaseDC(win, dc);
        sayWaits = 0;
        return 1;
    }
    return drawBar() || PnDraw();
}

static void layout(HWND w)
{
    RECT r;
    char s[8];
    int u = pnX > 1 ? 2 : 1, small = !pnX, h = 15, i, cw, y, cell, high;

    GetClientRect(w, &r);
    cw = r.right;
    sayH = 13;
    sayX = small ? 1 : 2 * u;
    sayW = cw - 2 * sayX;
    sayY = r.bottom - sayH;
    if (!small) {
        PnAdd(IDM_PLAY, 2 * u, 2, 58 * u, h, S_KEY, K_LIT, K_BACK, "", F_BUTTON);
        PnAdd(IDM_STOP, 62 * u, 2, 20 * u, h, S_KEY, K_TEXT, K_BACK, "\2", F_BUTTON);
        PnAdd(IDM_OPEN, 84 * u, 2, 24 * u, h, S_KEY, K_SOFT, K_BACK, "\6", F_BUTTON);
        PnAdd(IDC_NAME, 112 * u, 2, 108 * u, h, S_LEFT, K_LIT, K_WELL, "", 0);
        PnAdd(IDC_TIME, 224 * u, 2, 44 * u, h, S_LABEL | S_FIXED, K_LIT, K_WELL, "", 0);
        PnAdd(IDM_SPEAKER, 272 * u, 2, cw - 274 * u, h, S_KEY, K_SOFT, K_BACK, "\5PIT", F_BUTTON);
        y = 21;
    } else {
        PnAdd(IDM_PLAY, 1, 2, 50, h, S_KEY, K_LIT, K_BACK, "", F_BUTTON);
        PnAdd(IDM_STOP, 53, 2, 20, h, S_KEY, K_TEXT, K_BACK, "\2", F_BUTTON);
        PnAdd(IDM_OPEN, 75, 2, 22, h, S_KEY, K_SOFT, K_BACK, "\6", F_BUTTON);
        PnAdd(IDM_SPEAKER, 99, 2, cw - 100, h, S_KEY, K_SOFT, K_BACK, "\5PIT", F_BUTTON);
        PnAdd(IDC_NAME, 1, 19, 118, 12, S_LEFT, K_LIT, K_WELL, "", 0);
        PnAdd(IDC_TIME, 121, 19, cw - 122, 12, S_LABEL | S_MINI, K_LIT, K_WELL, "", 0);
        y = 35;
    }
    barX = sayX + 1;
    barY = y;
    barW = sayW - 2;
    barH = 7;
    y += barH + 5;
    high = (sayY - y - 3 - 17 - (small ? 14 : 18) - 6) / 2;
    if (high > 27)
        high = 27;
    cell = sayW / 8;
    for (i = 0; i < 16; i++) {
        wsprintf(s, "%d", i + 1);
        PnAdd(CHAN(i), sayX + i % 8 * cell, y + i / 8 * (high + 2), cell - 2 * u, high, S_KEY | S_FIXED, K_SOFT, K_BACK, i == 9 ? small ? "D" : "Drum" : s, F_BUTTON);
    }
    y += 2 * (high + 2) + 2;
    cell = sayW / 5;
    for (i = 0; i < 5; i++)
        PnAdd(VOICE(i), sayX + i * cell, y, cell - 2 * u, small ? 12 : 16, S_LABEL, K_SOFT, K_BACK, "", 0);
    y += small ? 15 : 20;
    cell = sayW / 3;
    PnAdd(IDM_AGAIN, sayX, y, cell - 2 * u, h, S_KEY, K_SOFT, K_BACK, small ? "Repeat" : "\15Repeat", F_BUTTON);
    PnAdd(IDM_FOLD, sayX + cell, y, cell - 2 * u, h, S_KEY, K_SOFT, K_BACK, "Octaves", F_BUTTON);
    PnAdd(IDM_ALL, sayX + 2 * cell, y, cell - 2 * u, h, S_KEY, K_SOFT, K_BACK, small ? "All on" : "All channels", F_BUTTON);
}

static int key(WORD a, LONG b)
{
    int held = (b & 0x40000000L) != 0;

    if (a >= '0' && a <= '9' && !held) {
        channel(a == '0' ? 9 : a - '1', 0);
        return 1;
    }
    if (GetKeyState(VK_CONTROL) < 0 && a == 'O') {
        choose(IDM_OPEN);
        return 1;
    }
    switch (a) {
    case VK_SPACE:
    case VK_RETURN: if (!held) choose(IDM_PLAY); return 1;
    case VK_ESCAPE: choose(IDM_STOP); return 1;
    case VK_LEFT:   choose(IDM_BACK); return 1;
    case VK_RIGHT:  choose(IDM_AHEAD); return 1;
    case VK_F1:     choose(IDM_KEYS); return 1;
    case VK_F3:     if (!held) choose(IDM_SPEAKER); return 1;
    case 'R':       if (!held) choose(IDM_AGAIN); return 1;
    case 'O':       if (!held) choose(IDM_FOLD); return 1;
    case 'A':       if (!held) choose(IDM_ALL); return 1;
    }
    return 0;
}

#ifdef SELFTEST
#include "MMTEST.H"
#endif

LONG FAR PASCAL WndProc(HWND w, unsigned m, WORD a, LONG b)
{
    PAINTSTRUCT ps;
    int x = (int)LOWORD(b), y = (int)HIWORD(b);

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
        if (!status[0])
            say("Space plays, F1 shows the keys");
        show();
        return 0;
    case WM_COMMAND:
        choose(a);
        return 0;
    case WM_INITMENUPOPUP:
        CheckMenuItem((HMENU)a, IDM_SPEAKER, pitOn ? MF_CHECKED : MF_UNCHECKED);
        CheckMenuItem((HMENU)a, IDM_AGAIN, again ? MF_CHECKED : MF_UNCHECKED);
        CheckMenuItem((HMENU)a, IDM_FOLD, fold ? MF_CHECKED : MF_UNCHECKED);
        break;
    case WM_LBUTTONDOWN:
        if (playing && y >= barY - 2 && y < barY + barH + 2 && x >= barX && x < barX + barW) {
            seek((DWORD)(x - barX) * (duration / barW));
            return 0;
        }                                       /* fall through */
    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONUP:
    case WM_MOUSEMOVE:
        PnMouse(m, b);
        return 0;
    case WM_RBUTTONDOWN:
        x = PnHit(x, y);
        if (x >= CHAN(0) && x < CHAN(16))
            channel(x - CHAN(0), 1);
        return 0;
    case WM_KEYDOWN:
        if (key(a, b))
            return 0;
        break;
    case WM_ACTIVATE:
        if (!a && pitOn && playing)             /* the speaker belongs to the window in front */
            finish("Stopped");
        break;
    case WM_TIMER:
        if (opened)
            message(MODM_SYNTHUPDATE, 0L);
        pump(GetTickCount());
#ifdef SELFTEST
        testTick();
#endif
        return 0;
    case WM_PAINT:
        BeginPaint(w, &ps);
        PnMark(&ps.rcPaint);
        if (ps.rcPaint.bottom > barY - 1 && ps.rcPaint.top < barY + barH + 1)
            barDrawn = -1;
        if (ps.rcPaint.bottom > sayY)
            sayWaits = 1;
        EndPaint(w, &ps);
        return 0;
    case WM_ENDSESSION:
        if (a)
            stop();
        return 0;
    case WM_CLOSE:
        stop();
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        KillTimer(w, PULSE);
        releaseDriver();
        freeFile();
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

    if (previous) {
        w = FindWindow("TandyMiniMIDI", NULL);
        if (w) {
            ShowWindow(w, SW_RESTORE);
            BringWindowToTop(w);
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
    strcat(file, "DEMO.MID");
    strcpy(path, appdir);
    strcat(path, "MIDIMAP.DRV");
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
    wc.hIcon = LoadIcon(inst, "MINIMIDI");
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = GetStockObject(BLACK_BRUSH);
    wc.lpszMenuName = "MINIMIDI";
    wc.lpszClassName = "TandyMiniMIDI";
    n = GetSystemMetrics(SM_CXSCREEN);
    w = RegisterClass(&wc) ? CreateWindow("TandyMiniMIDI", TITLE, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                     0, 0, n > 640 ? 640 : n, n < 320 ? 200 : 182, NULL, NULL, inst, NULL) : NULL;
    if (!w) {
        MessageBox(NULL, trouble, TITLE, MB_OK | MB_ICONEXCLAMATION);
        if (module >= 32)
            FreeLibrary(module);
        return 4;
    }
    ShowWindow(w, showHow);
    UpdateWindow(w);
    while (*cmd == ' ' || *cmd == '"')
        cmd++;
    if (*cmd && lstrlen(cmd) < 140) {           /* a file from File Manager or File, Run plays at once */
        lstrcpy(path, cmd);
        for (n = strlen(path); n && (path[n - 1] == '"' || path[n - 1] == ' '); )
            path[--n] = 0;
        openFile(path);
        PostMessage(w, WM_COMMAND, IDM_PLAY, 0L);
    }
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
