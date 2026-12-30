/* MML Fiddle for Windows 3.0 in real mode on an 8088: write music as text and play it.
 *
 * The language (MMLCORE.C) and the instrument driver (MIDIMAP.DRV) are those of src/win30/FIDDLE,
 * unchanged. This file is the window: a text screen, a lamp for every part, and help for the words.
 */
#define WINVER 0x0300
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include "MIDIAPI.H"
#include "MMLCORE.H"
#include "PANEL.H"
#include "BOX.H"
#include "FILEBOX.H"
#include "MMLFIDL.RH"
#define TITLE "MML Fiddle"
#define PULSE 1
#define TAB(i) (400 + (i))

static HINSTANCE instance, module;
static HWND win, editor;
static HBRUSH editBrush;
static MIDIPROC midi;
static DEBUGPROC debug;
static TOPEN openDesc;
static TCAPS caps;
static DWORD cookie;
static int opened, playing, dirty, named, changing, selected, pitOn, sayWaits;
static char source[8193], scratch[8193], file[144], appdir[144], status[80];
static BYTE programs[3];
static PNCTL list[20];
static MML_SCORE score;
static MML_ITER iter[MML_PARTS];
static MML_EVENT events[MML_PARTS];
static MML_ERROR error;
static int pending[MML_PARTS];
static BYTE sounding[MML_PARTS];
static DWORD startTick, position, duration, lampTick;
static unsigned pitWanted, pitSent, sent, finishedCount;
static DWORD pitAttack, pitSentAttack;
static int sayX, sayY, sayW, sayH, edX, edY, edW, edH;
static char *partName[5] = {"A", "B", "C", "N", "P"};
static char *trouble = "Windows could not make the window. Close another program and try again.";
static char demo[] = "MML2\r\n[A]\r\nT120 O4 L8 @KEYS C E G > C4 < G8 E C4\r\n[B]\r\nO3 @PAD C1\r\n[C]\r\nO4 @BELL G2 R2\r\n[N]\r\nT120 V9 [N35/16. R32 N42/16. R32 N38/16. R32 N42/16. R32]2 R8\r\n";
static char fresh[] = "MML2\r\n[A]\r\nT120 O4 L8 @KEYS \r\n[B]\r\nO3 L8 @PAD \r\n[C]\r\nO2 L4 @BASS \r\n[N]\r\nT120 L8 \r\n";
/* what the Insert menu types */
static char *word[14] = {"T120 ", "O4 ", "L8 ", "V11 ", "R4 ", "> ", "< ", "[C E G]2 ", "@KEYS ", "@ORGAN ", "@BASS ", "@PAD ", "@BELL ", "N38/8 "};
#ifdef SELFTEST
static int testing = 1;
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

/* ---- the driver, as in the published Fiddle ------------------------------- */

static DWORD message(WORD m, DWORD v)
{
    return midi ? midi(0, m, MIDI_COOKIE, v, 0L) : MMSYSERR_ERROR;
}

static void release(void)
{
    if (opened) {
        message(MODM_RESET, 0L);
        message(MODM_CLOSE, 0L);
        opened = 0;
    }
}

static void stop(void)
{
    int i, was = playing;

    playing = 0;
    for (i = 0; i < MML_PARTS; ++i)
        pending[i] = sounding[i] = 0;
    pitWanted = pitSent = 0;
    pitAttack = pitSentAttack = 0;
    release();
    if (was) {
        say("Stopped");
        show();
    }
}

static int acquire(void)
{
    DWORD r;

    cookie = 0L;
    if (!midi) {
        say("MIDIMAP.DRV is missing: copy the whole kit");
        return 0;
    }
    if (midi(0, MODM_GETDEVCAPS, 0L, (DWORD)(LPVOID)&caps, sizeof caps) || caps.wVoices != 3 ||
        caps.vDriverVersion < 0x0102 || caps.vDriverVersion >= 0x0200 || (score.low_pit && caps.vDriverVersion < PIT_LOW_VERSION)) {
        say("MIDIMAP.DRV is old: copy the whole kit");
        return 0;
    }
    if (score.present[MML_PIT_PART] && !GetProcAddress(GetModuleHandle("SOUND"), "TANDYPITVOICE")) {
        say("This sound driver has no speaker voice");
        return 0;
    }
    openDesc.hMidi = 0;
    openDesc.dwCallback = openDesc.dwInstance = 0L;
    r = midi(0, MODM_OPEN, (DWORD)(LPVOID)&cookie, (DWORD)(LPVOID)&openDesc, 0L);
    if (r) {
        say(r == MMSYSERR_ALLOCATED ? "Another program has the sound" : "The sound driver did not open");
        return 0;
    }
    opened = 1;
    if (cookie != MIDI_COOKIE || message(MODM_SYNTHCONFIG, 3L)) {
        release();
        say("MIDIMAP.DRV did not answer: copy the whole kit");
        return 0;
    }
    if (score.present[MML_PIT_PART] && midi(0, TANDY_PIT_CONFIG, MIDI_COOKIE, 1L, 1L)) {
        release();
        say("The speaker is not available");
        return 0;
    }
    return 1;
}

static void showError(void)
{
    char s[80];

    wsprintf(s, "Line %u: %s", error.line, (LPSTR)error.message);
    say(s);
    SendMessage(editor, EM_SETSEL, 0, MAKELONG(error.offset, error.offset + 1));
    SetFocus(editor);
}

static int nextEvent(int part)
{
    pending[part] = mml_next(&iter[part], &events[part], &error);
    if (pending[part] < 0) {
        stop();
        showError();
        return 0;
    }
    return 1;
}

static int emit(MML_EVENT *e)
{
    unsigned s = 0, a = 0, b = 0, c;

    if (e->kind == MML_NOTEON)
        sounding[e->part] = 1;
    if (e->kind == MML_NOTEOFF)
        sounding[e->part] = 0;
    if (e->part == MML_PIT_PART) {
        if (e->kind == MML_NOTEON) {
            pitWanted = e->pitch;
            pitAttack = e->when_ms;
        }
        if (e->kind == MML_NOTEOFF)
            pitWanted = 0;
        return 1;
    }
    c = e->part == 3 ? 9 : e->part;
    if (e->kind == MML_PROGRAM) {
        s = 0xc0 + c;
        a = e->program;
    }
    if (e->kind == MML_NOTEON) {
        s = 0x90 + c;
        a = e->pitch;
        b = e->velocity;
    }
    if (e->kind == MML_NOTEOFF) {
        s = 0x80 + c;
        a = e->pitch;
    }
    if (!s)
        return 1;
    if (message(MODM_DATA, (DWORD)s | ((DWORD)a << 8) | ((DWORD)b << 16))) {
        stop();
        say("The sound driver stopped");
        return 0;
    }
    ++sent;
    return 1;
}

static void pump(DWORD now)
{
    int i, best, count = 0, due;
    DWORD elapsed, value;

    if (!playing)
        return;
    elapsed = now - startTick;
    position = elapsed < duration ? elapsed : duration;
    while (playing && count < 64) {
        best = -1;
        for (i = 0; i < (int)score.part_count; ++i)
            if (pending[i] > 0 && (best < 0 || events[i].when_ms < events[best].when_ms ||
                (events[i].when_ms == events[best].when_ms && events[i].kind == MML_NOTEOFF && events[best].kind != MML_NOTEOFF)))
                best = i;
        if (best < 0) {
            stop();
            ++finishedCount;
            say("Finished");
            break;
        }
        if (events[best].when_ms > elapsed)
            break;
        if (elapsed - events[best].when_ms > 1000UL) {
            stop();
            say("Windows was too busy: sound released");
            break;
        }
        if (!emit(&events[best]) || !nextEvent(best))
            break;
        ++count;
    }
    /* The speaker follows after every state due now is known; an old attack is never played late. */
    if (playing && score.present[MML_PIT_PART]) {
        for (i = due = 0; i < (int)score.part_count; ++i)
            if (pending[i] > 0 && events[i].when_ms <= elapsed)
                due = 1;
        if (due || !pitWanted || pitWanted != pitSent || pitAttack != pitSentAttack) {
            if (pitSent) {
                value = 0x8fUL | ((DWORD)pitSent << 8);
                if (message(MODM_DATA, value)) {
                    stop();
                    return;
                }
            }
            pitSent = 0;
            if (!due && pitWanted) {
                value = 0x9fUL | ((DWORD)pitWanted << 8) | (1UL << 16);
                if (message(MODM_DATA, value)) {
                    stop();
                    return;
                }
                pitSent = pitWanted;
                pitSentAttack = pitAttack;
            }
        }
    }
    if (playing && message(MODM_SYNTHUPDATE, 0L)) {
        stop();
        say("The sound driver stopped");
    }
    if (playing && now - lampTick >= 110UL) {
        lampTick = now;
        show();
    }
}

static void play(void)
{
    int i;

    stop();
    GetWindowText(editor, source, sizeof source);
    sent = 0;
    if (!mml_validate(&score, source, strlen(source), programs, &error)) {
        showError();
        return;
    }
    if (score.present[MML_PIT_PART] && !pitOn) {
        if (testing || box(instance, win, "Part P plays on the PC speaker. Switch it on?", TITLE, BOX_YESNO) != IDYES) {
            say("Part P needs the PC speaker: F3");
            return;
        }
        pitOn = 1;
        SetFocus(editor);
    }
    duration = score.duration_ms;
    position = 0;
    for (i = 0; i < (int)score.part_count; ++i) {
        mml_reset(&iter[i], &score, i);
        if (!nextEvent(i))
            return;
    }
    say("Playing: Esc stops");
    playing = 1;                                /* finish the drawing before the clock starts */
    show();
    playing = 0;
    UpdateWindow(editor);
    while (PnDraw())
        ;
    if (!acquire()) {
        show();
        return;
    }
    startTick = lampTick = GetTickCount();
    playing = 1;
    pump(startTick);
}

/* ---- text and files ------------------------------------------------------- */

static int ask(char *text, int type)
{
    int r = box(instance, win, text, TITLE, type);
    SetFocus(editor);
    return r;
}

static char *leaf(char *path)
{
    char *s = strrchr(path, '\\');
    return s ? s + 1 : path;
}

static void setText(char *s)
{
    changing = 1;
    SetWindowText(editor, s);
    changing = 0;
}

static int saveScore(int as);
static int mayLeave(void)
{
    int r;
    if (!dirty || testing)
        return 1;
    r = ask("Save the changes to this score?", BOX_YESNOCANCEL);
    return r == IDNO || (r == IDYES && saveScore(0));
}

static int openScore(char *path)
{
    HFILE f = _lopen(path, OF_READ | OF_SHARE_DENY_WRITE);
    LONG length;
    int n, i, bad = 0;

    if (f == HFILE_ERROR) {
        say("Cannot open that file");
        return 0;
    }
    length = _llseek(f, 0L, 2);
    _llseek(f, 0L, 0);
    if (length < 0L || length > 8192L) {
        _lclose(f);
        say("That file is longer than 8192 letters");
        return 0;
    }
    n = _lread(f, scratch, (int)length);
    _lclose(f);
    if (n != (int)length)
        bad = 1;
    for (i = 0; i < n && !bad; ++i)
        if (!scratch[i] || (BYTE)scratch[i] > 127)
            bad = 1;
    if (bad) {
        say("That is not an MML text: nothing changed");
        return 0;
    }
    stop();
    scratch[n] = 0;
    setText(scratch);
    strcpy(file, path);
    dirty = 0;
    named = 1;
    say("Opened. F5 plays");
    show();
    return 1;
}

/* A new file is written first; the old one goes only when the new one is safe on the disk. */
static int saveScore(int as)
{
    char path[144], temp[144], old[144];
    OFSTRUCT of;
    HFILE f;
    int n, exists;

    stop();
    strcpy(path, file);
    if ((as || !named) && !testing && !fileBox(instance, win, "Save score", "MML", path, 1)) {
        SetFocus(editor);
        return 0;
    }
    SetFocus(editor);
    exists = OpenFile(path, &of, OF_EXIST) != HFILE_ERROR;
    if (exists && strcmp(path, file) && !testing && ask("That name is in use. Replace it?", BOX_YESNO) != IDYES)
        return 0;
    GetWindowText(editor, source, sizeof source);
    n = strlen(source);
    strcpy(temp, path);
    strcpy(strrchr(temp, '.'), ".$ML");
    strcpy(old, path);
    strcpy(strrchr(old, '.'), ".$BK");
    if (OpenFile(temp, &of, OF_EXIST) != HFILE_ERROR || OpenFile(old, &of, OF_EXIST) != HFILE_ERROR) {
        say("A temporary file is in the way: use a new name");
        return 0;
    }
    f = _lcreat(temp, 0);
    if (f == HFILE_ERROR) {
        say("Disk error: check space and write protection");
        return 0;
    }
    exists = exists ? 1 : 0;
    if ((int)_lwrite(f, source, n) != n || _lclose(f) == HFILE_ERROR || (exists && rename(path, old))) {
        _lclose(f);
        remove(temp);
        say("Disk error: check space and write protection");
        return 0;
    }
    if (rename(temp, path)) {
        if (exists)
            rename(old, path);
        remove(temp);
        say("Disk error: the old score is unchanged");
        return 0;
    }
    if (exists)
        remove(old);
    strcpy(file, path);
    dirty = 0;
    named = 1;
    say("Saved");
    show();
    return 1;
}

/* ---- the panel ------------------------------------------------------------ */

static void show(void)
{
    char s[24];
    int i;
    DWORD t = position / 1000UL;

    if (!win)
        return;
    wsprintf(s, "%s%s", (LPSTR)leaf(file), (LPSTR)(dirty ? " *" : ""));
    PnSet(IDC_NAME, s, -1, -1, -1);
    if (playing)
        wsprintf(s, "%lu:%02lu", t / 60, t % 60);
    else
        strcpy(s, "-:--");
    PnSet(IDC_TIME, s, -1, -1, -1);
    PnSet(IDM_PLAY, NULL, -1, playing ? K_BACK : K_LIT, playing ? K_LIT : K_BACK);
    PnSet(IDM_SPEAKER, NULL, -1, pitOn ? K_BACK : K_SOFT, pitOn ? K_L5 : K_BACK);
    for (i = 0; i < 5; i++) {
        t = playing ? sounding[i] != 0 : i == selected;
        PnSet(TAB(i), NULL, t ? S_PAD | S_FIXED : S_KEY | S_FIXED, t ? K_BACK : pnColors >= 16 ? K_L1 + i : K_SOFT, t ? K_L1 + i : K_BACK);
    }
    strcpy(s, selected < 3 ? (char *)mml_preset_name(programs[selected]) : selected == 3 ? "DRUMS" : "SPEAKER");
    PnSet(IDC_SOUND, s, -1, K_L1 + selected, -1);
}

static void choosePart(int p)
{
    int i, n, line = 1, target;
    char c, want = partName[p][0];

    selected = p;
    show();
    GetWindowText(editor, source, sizeof source);
    n = strlen(source);
    for (i = 0; i < n; ++i) {
        c = source[i];
        if (line && (c == ' ' || c == '\t' || c == '\r'))
            continue;
        if (line && c == '[' && i + 2 < n && (source[i + 1] == want || source[i + 1] == (char)(want + 32)) && source[i + 2] == ']') {
            target = (int)SendMessage(editor, EM_LINEFROMCHAR, i, 0L);
            SendMessage(editor, WM_SETREDRAW, FALSE, 0L);
            SendMessage(editor, EM_LINESCROLL, 0, MAKELONG(-(int)SendMessage(editor, EM_GETLINECOUNT, 0, 0L), 0));
            SendMessage(editor, EM_LINESCROLL, 0, MAKELONG(target, 0));
            for (i += 3; i < n && source[i] != '\n'; i++)
                ;
            SendMessage(editor, WM_SETREDRAW, TRUE, 0L);
            SendMessage(editor, EM_SETSEL, 0, MAKELONG(i + 1 < n ? i + 1 : n, i + 1 < n ? i + 1 : n));
            InvalidateRect(editor, NULL, TRUE);
            SetFocus(editor);
            return;
        }
        line = c == '\n';
    }
    say(p == 4 ? "No [P] here: it needs MML3 in the first line" : "This score has no such part yet");
    SetFocus(editor);
}

static void sound(int by)
{
    if (selected > 2) {
        say(selected == 3 ? "Part N: N35 kick, N38 snare, N42 hat" : "Part P has one sound: the PC speaker");
        return;
    }
    stop();
    programs[selected] = (BYTE)((programs[selected] + by * 16) & 127);
    say("The part starts with this sound; an @ in the text changes it");
    show();
}

static void command(int id)
{
    char path[144];

    if (id >= TAB(0) && id < TAB(5)) {
        choosePart(id - TAB(0));
        return;
    }
    if (id >= IDM_WORD && id < IDM_WORD + 14) {
        SendMessage(editor, EM_REPLACESEL, 0, (LONG)(LPSTR)word[id - IDM_WORD]);
        SetFocus(editor);
        return;
    }
    switch (id) {
    case IDM_PLAY:   if (playing) stop(); else play(); break;
    case IDM_STOP:   stop(); break;
    case IDM_NEW:
        if (mayLeave()) {
            stop();
            setText(fresh);
            strcpy(file, appdir);
            strcat(file, "SONG.MML");
            dirty = named = 0;
            say("Write notes after each part's first line");
            show();
        }
        break;
    case IDM_OPEN:
        strcpy(path, file);
        if (mayLeave() && fileBox(instance, win, "Open score", "MML", path, 0))
            openScore(path);
        break;
    case IDM_SAVE:   saveScore(0); break;
    case IDM_SAVEAS: saveScore(1); break;
    case IDM_EXIT:   PostMessage(win, WM_CLOSE, 0, 0L); return;
    case IDM_UNDO:   SendMessage(editor, EM_UNDO, 0, 0L); break;
    case IDM_CUT:    SendMessage(editor, WM_CUT, 0, 0L); break;
    case IDM_COPY:   SendMessage(editor, WM_COPY, 0, 0L); break;
    case IDM_PASTE:  SendMessage(editor, WM_PASTE, 0, 0L); break;
    case IDM_ALL:    SendMessage(editor, EM_SETSEL, 0, MAKELONG(0, 32767)); break;
    case IDM_NEXTSOUND: sound(1); break;
    case IDM_LASTSOUND: sound(-1); break;
    case IDM_SPEAKER:
        stop();
        pitOn = !pitOn;
        say(pitOn ? "PC speaker on: part P will sound" : "PC speaker off");
        show();
        break;
    case IDM_KEYS:
        stop();
        ask("C D E F G A B notes, C# sharp, R rest\nC4 quarter, C8. dotted; L8 sets the length\nO4 octave, > up, < down, T120 tempo\n"
            "V0 to V15 volume, @BASS sound\n[C E]2 twice; [A] [B] [C] tones, [N] drums,\n[P] speaker (MML3)\nF5 play, Esc stop, Ctrl+S save", BOX_OK);
        break;
    case IDM_ABOUT:
        stop();
        ask("MML Fiddle\nMusic as text for three tones, drums\nand the PC speaker\n\nBeats Lab exports scores for it", BOX_OK);
        break;
    }
    SetFocus(editor);
}

static void layout(HWND w)
{
    RECT r;
    int u = pnX > 1 ? 2 : 1, small = !pnX, h = 15, i, cw, y = 2, tw;

    GetClientRect(w, &r);
    cw = r.right;
    if (!small) {
        PnAdd(IDM_PLAY, 2 * u, y, 46 * u, h, S_KEY, K_LIT, K_BACK, "\1Play", F_BUTTON);
        PnAdd(IDM_STOP, 50 * u, y, 20 * u, h, S_KEY, K_TEXT, K_BACK, "\2", F_BUTTON);
        PnAdd(IDC_NAME, 74 * u, y, 112 * u, h, S_LEFT, K_LIT, K_WELL, "", 0);
        PnAdd(IDC_TIME, 190 * u, y, 44 * u, h, S_LABEL | S_FIXED, K_LIT, K_WELL, "", 0);
        PnAdd(IDM_SPEAKER, 238 * u, y, 46 * u, h, S_KEY, K_SOFT, K_BACK, "\5PIT", F_BUTTON);
        PnAdd(IDM_OPEN, 288 * u, y, cw - 290 * u, h, S_KEY, K_SOFT, K_BACK, "\6", F_BUTTON);
        y += h + 2;
        tw = 30 * u;
        for (i = 0; i < 5; i++)
            PnAdd(TAB(i), 2 * u + i * (tw + 2 * u), y, tw, 14, S_KEY | S_FIXED, K_SOFT, K_BACK, partName[i], F_BUTTON);
        PnAdd(IDM_LASTSOUND, 176 * u, y, 18 * u, 14, S_KEY, K_SOFT, K_BACK, "\7", F_BUTTON);
        PnAdd(IDC_SOUND, 196 * u, y, 70 * u, 14, S_LABEL | S_FIXED, K_L1, K_WELL, "", 0);
        PnAdd(IDM_NEXTSOUND, 268 * u, y, 18 * u, 14, S_KEY, K_SOFT, K_BACK, "\10", F_BUTTON);
    } else {
        PnAdd(IDM_PLAY, 1, y, 24, h, S_KEY, K_LIT, K_BACK, "\1", F_BUTTON);
        PnAdd(IDM_STOP, 26, y, 16, h, S_KEY, K_TEXT, K_BACK, "\2", F_BUTTON);
        PnAdd(IDC_NAME, 44, y, 60, h, S_LEFT | S_MINI, K_LIT, K_WELL, "", 0);
        PnAdd(IDC_TIME, 105, y, 22, h, S_LABEL | S_MINI, K_LIT, K_WELL, "", 0);
        PnAdd(IDM_SPEAKER, 129, y, cw - 130, h, S_KEY, K_SOFT, K_BACK, "PIT", F_BUTTON);
        y += h + 2;
        for (i = 0; i < 5; i++)
            PnAdd(TAB(i), 1 + i * 16, y, 15, 14, S_KEY | S_FIXED, K_SOFT, K_BACK, partName[i], F_BUTTON);
        PnAdd(IDM_LASTSOUND, 84, y, 13, 14, S_KEY, K_SOFT, K_BACK, "<", F_BUTTON);
        PnAdd(IDC_SOUND, 98, y, 44, 14, S_LABEL | S_MINI, K_L1, K_WELL, "", 0);
        PnAdd(IDM_NEXTSOUND, 143, y, 13, 14, S_KEY, K_SOFT, K_BACK, ">", F_BUTTON);
    }
    sayX = small ? 1 : 2 * u;
    sayW = cw - 2 * sayX;
    sayH = 12;
    sayY = r.bottom - sayH;
    edX = 0;
    edY = y + 16;
    edW = cw;
    edH = sayY - edY;
}

#ifdef SELFTEST
#include "MFTEST.H"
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
        editBrush = CreateSolidBrush(pnRGB[K_BACK]);
        editor = CreateWindow("edit", "", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_VSCROLL | ES_MULTILINE | ES_AUTOVSCROLL,
                              edX, edY, edW, edH, w, (HMENU)IDC_EDIT, instance, NULL);
        if (!editor || !SetTimer(w, PULSE, 55, NULL)) {
            trouble = editor ? "No Windows timer is free. Close another program and try again." : "Not enough memory. Close another program and try again.";
            return -1;
        }
        SendMessage(editor, WM_SETFONT, (WORD)GetStockObject(SYSTEM_FIXED_FONT), 0L);
        SendMessage(editor, EM_LIMITTEXT, 8192, 0L);
        setText(demo);
        if (!status[0])
            say("F5 plays, F1 explains the words");
        show();
        return 0;
    case WM_CTLCOLOR:
        if (HIWORD(b) == CTLCOLOR_EDIT) {
            SetTextColor((HDC)a, pnRGB[K_LIT]);
            SetBkColor((HDC)a, pnRGB[K_BACK]);
            return (LONG)(WORD)editBrush;
        }
        break;
    case WM_COMMAND:
        if (a == IDC_EDIT) {
            if (HIWORD(b) == EN_CHANGE && !changing) {
                if (playing)
                    stop();
                if (!dirty) {
                    dirty = 1;
                    show();
                }
            }
            if (HIWORD(b) == EN_ERRSPACE)
                say("The text is full");
        } else
            command(a);
        return 0;
    case WM_INITMENUPOPUP:
        CheckMenuItem((HMENU)a, IDM_SPEAKER, pitOn ? MF_CHECKED : MF_UNCHECKED);
        EnableMenuItem((HMENU)a, IDM_UNDO, SendMessage(editor, EM_CANUNDO, 0, 0L) ? MF_ENABLED : MF_GRAYED);
        return 0;
    case WM_SETFOCUS:
        SetFocus(editor);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
    case WM_LBUTTONUP:
    case WM_MOUSEMOVE:
        PnMouse(m, b);
        return 0;
    case WM_TIMER:
        pump(GetTickCount());
#ifdef SELFTEST
        testTick();
#endif
        return 0;
    case WM_ACTIVATE:
        if (!a && playing)
            stop();
        break;
    case WM_PAINT:
        BeginPaint(w, &ps);
        PnMark(&ps.rcPaint);
        if (ps.rcPaint.bottom > sayY)
            sayWaits = 1;
        EndPaint(w, &ps);
        return 0;
    case WM_QUERYENDSESSION:
        stop();
        return mayLeave();
    case WM_ENDSESSION:
        if (a)
            stop();
        return 0;
    case WM_CLOSE:
        stop();
        if (mayLeave())
            DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        KillTimer(w, PULSE);
        stop();
        win = NULL;
        PnStop();
        if (editBrush)
            DeleteObject(editBrush);
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProc(w, m, a, b);
}

static int shortcut(WORD k)
{
    if (GetKeyState(VK_CONTROL) < 0)
        switch (k) {
        case 'N': command(IDM_NEW); return 1;
        case 'O': command(IDM_OPEN); return 1;
        case 'S': command(IDM_SAVE); return 1;
        case 'A': command(IDM_ALL); return 1;
        }
    switch (k) {
    case VK_ESCAPE: stop(); return 1;
    case VK_F1: command(IDM_KEYS); return 1;
    case VK_F3: command(IDM_SPEAKER); return 1;
    case VK_F5: command(IDM_PLAY); return 1;
    case VK_F6: command(IDM_NEXTSOUND); return 1;
    case VK_F7: choosePart((selected + 1) % 5); return 1;
    }
    return 0;
}

int PASCAL WinMain(HINSTANCE inst, HINSTANCE previous, LPSTR cmd, int showHow)
{
    WNDCLASS wc;
    HWND w;
    MSG g;
    char path[144];
    OFSTRUCT of;
    int i, n;

    if (previous) {
        w = FindWindow("TandyMMLFiddle", NULL);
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
    strcat(file, "SONG.MML");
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
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIcon(inst, "FIDDLE");
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = GetStockObject(BLACK_BRUSH);
    n = GetSystemMetrics(SM_CXSCREEN);
    wc.lpszMenuName = n < 320 ? "SMALL" : "FIDDLE";
    wc.lpszClassName = "TandyMMLFiddle";
    w = RegisterClass(&wc) ? CreateWindow("TandyMMLFiddle", TITLE, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX | WS_CLIPCHILDREN,
                     0, 0, n > 640 ? 640 : n, n < 320 ? 200 : 182, NULL, NULL, inst, NULL) : NULL;
    if (!w) {
        MessageBox(NULL, trouble, TITLE, MB_OK | MB_ICONEXCLAMATION);
        if (module >= 32)
            FreeLibrary(module);
        return 4;
    }
    ShowWindow(w, showHow);
    UpdateWindow(w);
    SetFocus(editor);
    while (*cmd == ' ')
        cmd++;
    if (*cmd && lstrlen(cmd) < 140) {
        lstrcpy(path, cmd);
        openScore(path);
    }
    for (;;) {
        if (win && !IsIconic(win) && (sayWaits || PnWaiting())) {
            if (!PeekMessage(&g, NULL, 0, 0, PM_REMOVE)) {
                pump(GetTickCount());
                if (!PnDraw()) {
                    HDC dc = GetDC(win);
                    PnLine(dc, sayX, sayY, sayW, sayH, K_SOFT, K_BACK, status);
                    ReleaseDC(win, dc);
                    sayWaits = 0;
                }
                continue;
            }
            if (g.message == WM_QUIT)
                break;
        } else if (!GetMessage(&g, NULL, 0, 0))
            break;
        if (g.message == WM_KEYDOWN && (g.hwnd == win || g.hwnd == editor) && shortcut(g.wParam))
            continue;
        TranslateMessage(&g);
        DispatchMessage(&g);
    }
#ifdef SELFTEST
    testEnd();
#endif
    if (module >= 32)
        FreeLibrary(module);
    return 0;
}
