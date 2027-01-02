/* Tandy Winamp for Windows 3.0 in real mode on an 8088: MIDI, VGM, VGZ, MOD, TND and SND.
 *
 * The decoders (FMTAPP, RAWAPP and what they use), the playlist (PLLIST) and the MIDI service
 * (MCITNDY.DLL) are those of src/win30/PLAYER and experimental/WINLIB30, unchanged. This file is
 * the window, and the things around a song: next and previous, repeat, length, a kept playlist.
 */
#define WINVER 0x0300
#include <windows.h>
#include <string.h>
#include <io.h>
#include "LWAUDIO.H"
#include "FMTAPP.H"
#include "PLLIST.H"
#include "PANEL.H"
#include "BOX.H"
#include "FILEBOX.H"
#include "LISTLINE.H"
#include "MINIPLAY.RH"
#define TITLE "Tandy Winamp"
#define TYPES "MID;VGM;VGZ;MOD;TND;SND"
#define ROW(i) (400 + (i))
#define ROWS 10
#define DIGIT(i) (430 + (i))

typedef DWORD (FAR PASCAL *CMD)(WORD, WORD, DWORD, DWORD);
typedef WORD (FAR PASCAL *ONE)(WORD);
typedef WORD (FAR PASCAL *BANKSET)(WORD, WORD);
typedef WORD (FAR PASCAL *PUMP)(void);
static CMD command;
static BANKSET setBank;
typedef WORD (FAR PASCAL *BANKCOUNT)(void);
static WORD banks=2;
static BANKCOUNT countBanks;
static const char *bankName[4]={"Default","Chamber","Stage","Reference"};
static PUMP midiPump, midiIdle;             /* the second one uses spare time */
static WORD spare;                          /* it has not said no yet */

static HINSTANCE instance;
static HMODULE module, held;
static HWND win;
static PLLModel songs;
static PNCTL list[48];
static WORD device, playing, paused, rawKind, formatKind, bank, repeat, opening, cancelled, closeAfter;
static int now = -1, top, rows, closing, wantSong = -1, listChanged, saved;
static DWORD lastService, lastMeter, openTick, length;
static char directory[144], ini[144], status[64], text[180];
static MCOPEN op;
static MCGEN gp;
static MCSTATUS st;
static int meterX, meterY, meterW, meterH, meterGap, level[4], levelsGone;
static int barX, barY, barW, barDone, barGone, sayX, sayY, sayW, sayH, sayWaits;
static WORD second = 0xffff;
static char *trouble = "Windows could not make the window. Close another program and try again.";

static void show(void);

static void say(char *s)
{
    if (strcmp(status, s)) {
        strncpy(status, s, sizeof status - 1);
        sayWaits = 1;
    }
}

static void showStatus(void)
{
    HDC dc;

    if (!win || !sayWaits)
        return;
    dc = GetDC(win);
    PnLine(dc, sayX, sayY, sayW, sayH, K_LIT, K_WELL, status);
    ReleaseDC(win, dc);
    sayWaits = 0;
}

/* Every kind of song needs the clock. Windows moves half its memory around to load it, which takes
   1.6 seconds on an 8088: do it once, as soon as the window stands. */
static void hold(void)
{
    char path[144];

    held = 1;
    strcpy(path, directory);
    strcat(path, "RAWCLK.DLL");
    held = LoadLibrary(path);
    if (!held)
        held = 1;
}

static char *leaf(const char *path)
{
    char *s = strrchr((char *)path, '\\');
    return s ? s + 1 : (char *)path;
}

/* ---- songs ---------------------------------------------------------------- */

static void clock(WORD s)
{
    char d[2];
    int i;

    if (s == second)
        return;
    second = s;
    d[1] = 0;
    for (i = 0; i < 4; i++) {
        d[0] = (char)('0' + (int)(i == 0 ? s / 600 % 10 : i == 1 ? s / 60 % 10 : i == 2 ? s % 60 / 10 : s % 10));
        PnSet(DIGIT(i), d, -1, -1, -1);
    }
}

/* 1: the driver is still busy; it is asked again at every timer tick */
static WORD closeSong(void)
{
    playing = paused = 0;
    closing = 1;
    if (formatKind && FmtClose())
        return 1;
    formatKind = 0;
    if (rawKind && RawClose())
        return 1;
    rawKind = 0;
    if (device) {
        command(device, MC_STOP, 0L, 0L);
        if (command(device, MC_CLOSE, 0L, 0L))
            return 1;
        device = 0;
    }
    closing = 0;
    length = 0;
    barGone = 1;
    return 0;
}

static void ended(char *why)
{
    wantSong = -1;
    closeSong();                                /* if it is still busy, the timer goes on with it */
    say(why);
    show();
}

/* A big file is read before it plays. The window stays alive, and Esc or Stop gives up. */
static WORD progress(WORD phase, DWORD done, DWORD total)
{
    MSG g;
    int n = 0;

    if (cancelled)
        return 0;
    if (GetTickCount() - openTick < 110UL)
        return 1;
    openTick = GetTickCount();
    if (phase == FMT_INFLATE && total) {
        wsprintf(text, "Opening %u%%", (WORD)(done >= total ? 100UL : done * 100UL / total));
        say(text);
    } else
        say("Checking");
    showStatus();
    while (n++ < 16 && PeekMessage(&g, NULL, 0, 0, PM_REMOVE)) {
        if (g.message == WM_QUIT) {
            cancelled = closeAfter = 1;
            PostQuitMessage(g.wParam);
            break;
        }
        if (g.message == WM_KEYDOWN && g.wParam == VK_ESCAPE) {
            cancelled = 1;
            continue;
        }
        TranslateMessage(&g);
        DispatchMessage(&g);
    }
    return !cancelled;
}

static int isType(char *path, char *type)
{
    int n = strlen(path);
    return n > 4 && !lstrcmpi(path + n - 4, type);
}

static int start(int i)
{
    char *path = (char *)PLLGet(&songs, i);
    DWORD r;

    wantSong = -1;
    if (!path)
        return 0;
    if (closeSong()) {                          /* the last song is still closing: then this one */
        wantSong = i;
        return 0;
    }
    now = i;
    second = 0xffff;
    clock(0);
    say("Opening");
    show();
    PnNow(IDC_GLASS);
    PnNow(IDC_NAME);
    showStatus();
    if (isType(path, ".VGM") || isType(path, ".VGZ"))
        formatKind = 3;
    else if (isType(path, ".MOD"))
        formatKind = 4;
    else if (isType(path, ".TND"))
        rawKind = 1;
    else if (isType(path, ".SND"))
        rawKind = 2;
    if (formatKind) {
        opening = 1;
        cancelled = closeAfter = 0;
        openTick = GetTickCount() - 110UL;
        r = FmtOpen(path, formatKind);
        opening = 0;
        if (r) {
            strcpy(text, FmtReason());
            closeSong();
            say(text);
        }
        if (closeAfter) {
            if (!closeSong())
                PostMessage(win, WM_CLOSE, 0, 0L);
            return 0;
        }
        if (r)
            return 0;
    } else if (rawKind) {
        r = RawOpen(path, rawKind);
        if (r) {
            closeSong();
            wsprintf(text, "Cannot play this file (%lu)", r);
            say(text);
            return 0;
        }
    } else {
        op.callback = 0;
        op.type = (LPCSTR)523UL;
        op.element = path;
        op.alias = 0;
        r = command(0, MC_OPEN, MC_ELEMENT | MC_TYPE | MC_TYPEID, (DWORD)(LPVOID)&op);
        if (!r) {
            device = op.device;
            if (setBank(device, bank))
                r = 1;
            st.item = MC_LENGTH;
            if (!r && !command(device, MC_STATUS, MC_ITEM, (DWORD)(LPVOID)&st))
                length = st.result;
            gp.callback = (DWORD)win;
            if (!r)
                r = command(device, MC_PLAY, MC_NOTIFY, (DWORD)(LPVOID)&gp);
        }
        if (r) {
            closeSong();
            say(r == MC_BADFILE ? "This is not a playable MIDI file" : r == MC_BUSY ? "Another program has the sound" : "Cannot play this file");
            return 0;
        }
    }
    playing = 1;
    lastService = GetTickCount();
    say("Playing");
    show();
    return 1;
}

static void finished(void)
{
    int next = now + 1;

    if (next >= (int)songs.count)
        next = repeat ? 0 : -1;
    if (next < 0) {
        ended("Finished");
        return;
    }
    if (songs.selected == (WORD)now)            /* the bar follows the music */
        PLLSelect(&songs, next, rows);
    start(next);
}

static void service(void)
{
    DWORD t = GetTickCount();
    WORD r;

    if (closing && !opening) {
        if (!closeSong()) {
            if (wantSong >= 0)
                start(wantSong);
            else
                show();
        }
        return;
    }
    if (!playing || opening || t - lastService < 55UL)
        return;
    lastService = t;
    if (formatKind) {
        r = FmtPump();
        if (r == 0)
            finished();
        else if (r != 1) {
            strcpy(text, FmtReason());
            ended(text);
        }
    } else if (rawKind) {
        r = RawPump();
        if (r == 0)
            finished();
        else if (r != 1)
            ended("Windows was too busy: sound released");
    } else if (midiPump) {
        midiPump();
        spare = midiIdle != 0;
    }
}

static void pauseSong(void)
{
    WORD r;

    if (!playing)
        return;
    if (rawKind) {
        say("This kind of song cannot pause");
        return;
    }
    r = formatKind ? FmtPause() : (WORD)(command(device, paused ? MC_RESUME : MC_PAUSE, 0L, 0L) != 0L);
    if (r) {
        say("Cannot pause right now");
        return;
    }
    paused = !paused;
    say(paused ? "Paused" : "Playing");
    show();
}

static void step(int by)
{
    int n = songs.count, i = (now < 0 ? (int)songs.selected : now) + by;

    if (!n)
        return;
    if (i >= n)
        i = 0;
    if (i < 0)
        i = n - 1;
    PLLSelect(&songs, i, rows);
    if (playing || closing)
        start(i);
    else {
        now = -1;
        show();
    }
}

/* ---- the list ------------------------------------------------------------- */

static void showList(void)
{
    int i, n, pick;
    char s[24];

    n = songs.selected;
    if (n < (int)songs.count) {
        if (n < top)
            top = n;
        if (n >= top + rows)
            top = n - rows + 1;
    }
    if (top > (int)songs.count - rows)
        top = songs.count - rows;
    if (top < 0)
        top = 0;
    for (i = 0; i < rows; i++) {
        n = top + i;
        pick = n == (int)songs.selected && n < (int)songs.count;
        if (n < (int)songs.count) {
            wsprintf(s, "%s%d. %s", (LPSTR)(n == now ? "\1" : pnX > 1 ? "  " : " "), n + 1, (LPSTR)leaf(PLLGet(&songs, n)));
            s[PN_TEXT - 1] = 0;
        } else
            s[0] = 0;
        PnSet(ROW(i), s, -1, pick ? K_BACK : n == now ? K_TEXT : K_LIT, pick ? K_LIT : K_BACK);
    }
}

static void show(void)
{
    char *p = (char *)PLLGet(&songs, now >= 0 ? now : (int)songs.selected);

    if (!win)
        return;
    PnSet(IDC_NAME, p ? leaf(p) : "No songs yet", -1, -1, -1);
    PnSet(IDM_PLAY, NULL, -1, playing && !paused ? K_BACK : K_LIT, playing && !paused ? K_LIT : K_BACK);
    PnSet(IDM_PAUSE, NULL, -1, paused ? K_BACK : K_WARN, paused ? K_WARN : K_BACK);
    PnSet(IDM_REPEAT, NULL, -1, repeat ? K_BACK : K_SOFT, repeat ? K_L1 : K_BACK);
    PnSet(IDM_BANK, bank==3&&!pnX?"Ref.":bankName[bank], -1, bank ? K_BACK : K_SOFT, bank ? K_L4 : K_BACK);
    showList();
}

static int addSong(char *path)
{
    PLLAddStatus r = PLLAdd(&songs, path);

    if (r == PLL_ADD_ADDED)
        listChanged = 1;
    return r == PLL_ADD_ADDED;
}

static void addFolder(char *folder)
{
    struct find_t f;
    char *t, path[160];
    int n = strlen(folder), added = 0;

    for (t = TYPES; t; t = strchr(t, ';') ? strchr(t, ';') + 1 : NULL) {
        strcpy(path, folder);
        if (n && folder[n - 1] != '\\')
            strcat(path, "\\");
        strcat(path, "*.");
        strncat(path, t, 3);
        if (_dos_findfirst(path, _A_NORMAL | _A_RDONLY | _A_ARCH, &f))
            continue;
        do {
            strcpy(strrchr(path, '\\') + 1, f.name);
            added += addSong(path);
        } while (songs.count < PLL_CAPACITY && !_dos_findnext(&f));
    }
    wsprintf(text, songs.count >= PLL_CAPACITY ? "%d added: the list is full" : "%d songs added", added);
    say(text);
}

static void add(void)
{
    char path[144];
    int r, n = songs.count;

    strcpy(path, songs.count ? (char *)PLLGet(&songs, songs.count - 1) : directory);
    fbAll = "Add &all in this folder";
    r = fileBox(instance, win, "Add songs", TYPES, path, 0);
    fbAll = NULL;
    SetFocus(win);
    if (r == 1)
        say(addSong(path) ? "Added" : songs.count >= PLL_CAPACITY ? "The list is full: 32 songs" : "Already in the list");
    if (r == 2)
        addFolder(path);
    if ((int)songs.count > n)
        PLLSelect(&songs, n, rows);
    show();
}

static void removeSong(void)
{
    int i = songs.selected;

    if (i >= (int)songs.count)
        return;
    if (i == now) {
        if (closeSong())
            return;
        now = -1;
        say("Stopped");
    } else if (i < now)
        now--;
    PLLRemove(&songs, i, rows);
    listChanged = 1;
    show();
}

/* The list is a plain M3U text beside the program. A name without a folder means the folder of the
 * program, so that the whole kit can move. */
static void listFile(char *path, char *extension)
{
    strcpy(path, directory);
    strcat(path, "WINAMP.");
    strcat(path, extension);
}

static void listSong(void)
{
    if (!access(listText, 0))
        PLLAdd(&songs, listText);
}

static void loadList(void)
{
    HFILE f;
    static char buf[513];
    char path[144], old[144];
    int n, i;

    listFile(path, "M3U");
    if (access(path, 0)) {                      /* saving was interrupted between two names */
        listFile(old, "$BK");
        if (!access(old, 0) && rename(old, path))
            strcpy(path, old);
    }
    f = _lopen(path, OF_READ);
    if (f == HFILE_ERROR)
        return;
    saved = 1;
    while ((n = (int)_lread(f, buf, 512)) > 0)
        for (i = 0; i < n; i++)
            if (listByte((BYTE)buf[i], directory))
                listSong();
    if (listByte(LIST_END, directory))          /* the last line may have no end */
        listSong();
    _lclose(f);
}

/* 1 when the file holds the list. The new list is complete on the disk before anything happens to the
 * old one, which goes last: a full disk or a power cut never costs both. */
static int saveList(void)
{
    HFILE f;
    char path[144], temp[144], old[144];
    int i, bad = 0, n, exists;
    char *p;

    if (!listChanged)
        return 1;
    listFile(path, "M3U");
    listFile(temp, "$$$");
    listFile(old, "$BK");
    exists = !access(path, 0);
    if (exists && access(path, 2))              /* write protected on purpose */
        return 0;
    f = _lcreat(temp, 0);
    if (f == HFILE_ERROR)
        return 0;
    for (i = 0; i < (int)songs.count && !bad; i++) {
        p = (char *)PLLGet(&songs, i);
        n = strlen(directory);
        if (!strncmp(p, directory, n) && !strchr(p + n, '\\') && p[n] != '#')    /* a comment */
            p += n;
        wsprintf(text, "%s\r\n", (LPSTR)p);
        n = strlen(text);
        bad = (int)_lwrite(f, text, n) != n;
    }
    if (_lclose(f) == HFILE_ERROR)
        bad = 1;
    if (!bad && exists) {
        remove(old);                            /* left over: the list itself is there */
        bad = rename(path, old);
    }
    if (bad) {
        remove(temp);
        return 0;
    }
    if (rename(temp, path)) {
        if (exists)
            rename(old, path);
        remove(temp);
        return 0;
    }
    remove(old);
    listChanged = 0;
    return 1;
}

/* Leaving: 0 if the list could not be saved and the user wants to do something about it */
static int listDone(void)
{
    return saveList() || box(instance, win, "The song list could not be saved. Check space and write protection. Leave anyway? The old list stays.",
                             TITLE, BOX_YESNO) == IDYES;
}

/* ---- meters and progress -------------------------------------------------- */

static void meters(void)
{
    static ONE debug;
    HMODULE raw;
    HDC dc;
    WORD v = 0xffff;
    int i, h;
    DWORD t = GetTickCount();

    if (!levelsGone && t - lastMeter < 160UL)
        return;
    lastMeter = t;
    raw = playing && !paused ? GetModuleHandle("RAWCLK") : 0;
    if (raw) {                                  /* the volumes now sounding, 15 is silent */
        debug = (ONE)GetProcAddress(raw, (LPSTR)6L);
        if (debug && debug(1) && !(debug(22) && debug(0) < 200))
            v = debug(34);
        else if (debug && debug(1))
            return;                             /* the queue comes first */
    }
    dc = GetDC(win);
    for (i = 0; i < 4; i++, v >>= 4) {
        h = (15 - (v & 15)) * meterH / 15;
        if (levelsGone) {
            PnFill(dc, meterX + i * meterGap, meterY, meterW, meterH, K_WELL);
            level[i] = 0;
        }
        if (h > level[i])
            PnFill(dc, meterX + i * meterGap, meterY + meterH - h, meterW, h - level[i], K_L1 + i);
        else if (h < level[i])
            PnFill(dc, meterX + i * meterGap, meterY + meterH - level[i], meterW, level[i] - h, K_WELL);
        level[i] = h;
    }
    if (levelsGone && pnColors < 16)
        PnFill(dc, meterX, meterY + meterH, 3 * meterGap + meterW, 1, K_SOFT);
    levelsGone = 0;
    ReleaseDC(win, dc);
}

static void tick(void)
{
    DWORD p = 0;
    HDC dc;
    int n;

    service();
    if (playing && !opening) {
        if (formatKind)
            p = FmtPosition();
        else if (rawKind)
            p = RawPosition();
        else {
            st.item = MC_POSITION;
            if (!command(device, MC_STATUS, MC_ITEM, (DWORD)(LPVOID)&st))
                p = st.result;
        }
        if (!playing)
            return;
        clock((WORD)(p / 1000UL));
    }
    if (IsIconic(win) || opening)
        return;
    n = length ? (int)((p > length ? length : p) / 100UL * barW / (length / 100UL + 1)) : 0;
    if (barGone || n != barDone) {
        dc = GetDC(win);
        if (barGone || n < barDone)
            PnFill(dc, barX, barY, barW, 2, length ? K_SOFT : K_WELL);
        if (n)
            PnFill(dc, barX, barY, n, 2, K_LIT);
        ReleaseDC(win, dc);
        barDone = n;
        barGone = 0;
    }
    meters();
}

/* ---- commands ------------------------------------------------------------- */

static void about(int keys)
{
    box(instance, win, keys ? "Enter plays, Space pauses, Esc stops\nLeft and Right: last and next song\nIns adds, Del removes\n"
                              "R repeat, B MIDI sound bank\nWINAMP.M3U keeps the list" :
        "Tandy Winamp\nMIDI, VGM, VGZ, MOD, TND and SND\non the Tandy sound chip\n\nThe meters show the three tones and\nthe noise that the chip is playing", TITLE, BOX_OK);
    SetFocus(win);
}

static void choose(int id)
{
    switch (id) {
    case IDM_PLAY:
        if (paused)
            pauseSong();
        else if (songs.selected < songs.count)
            start(songs.selected);
        else
            say("Add a song first");
        break;
    case IDM_PAUSE:  pauseSong(); break;
    case IDM_STOP:
        if (playing || closing)
            ended("Stopped");
        break;
    case IDM_NEXT:   step(1); break;
    case IDM_LAST:   step(-1); break;
    case IDM_ADD:    add(); break;
    case IDM_REMOVE: removeSong(); break;
    case IDM_CLEAR:
        if (songs.count && box(instance, win, "Remove every song from the list? The files stay where they are.", TITLE, BOX_YESNO) == IDYES &&
            !closeSong()) {
            PLLClear(&songs);
            now = -1;
            listChanged = 1;
            say("The list is empty");
            show();
        }
        SetFocus(win);
        break;
    case IDM_REPEAT:
        repeat = !repeat;
        WritePrivateProfileString("FauxBlaster", "Repeat", repeat ? "1" : "0", ini);
        say(repeat ? "The list plays again and again" : "The list plays once");
        show();
        break;
    case IDM_BANK: {
        WORD next=(bank+1)%banks;
        if (device && setBank(device, next)) {
            say("The sound bank is not available");
            break;
        }
        bank=next;
        WritePrivateProfileString("FauxBlaster","Bank",bank==0?"0":bank==1?"1":bank==2?"2":"3",ini);
        wsprintf(text,"MIDI plays with the %s sounds",(LPSTR)bankName[bank]);say(text);
        show();
        break;
    }
    case IDM_KEYS:   about(1); break;
    case IDM_ABOUT:  about(0); break;
    case IDM_EXIT:   PostMessage(win, WM_CLOSE, 0, 0L); break;
    }
}

static void pick(int i)
{
    if (i >= 0 && i < (int)songs.count && PLLSelect(&songs, i, rows) == PLL_OK) {
        if (!playing && !paused)
            now = -1;
        show();
    }
}

static void key(WORD k)
{
    int s = songs.selected;

    switch (k) {
    case VK_RETURN: paused ? pauseSong() : choose(IDM_PLAY); break;
    case VK_SPACE:  playing ? pauseSong() : choose(IDM_PLAY); break;
    case VK_F5:     choose(IDM_PLAY); break;
    case VK_F6:     pauseSong(); break;
    case VK_ESCAPE: choose(IDM_STOP); break;
    case VK_LEFT:   step(-1); break;
    case VK_RIGHT:  step(1); break;
    case VK_UP:     pick(s - 1); break;
    case VK_DOWN:   pick(s + 1); break;
    case VK_PRIOR:  pick(s - rows < 0 ? 0 : s - rows); break;
    case VK_NEXT:   pick(s + rows >= (int)songs.count ? songs.count - 1 : s + rows); break;
    case VK_HOME:   pick(0); break;
    case VK_END:    pick(songs.count - 1); break;
    case VK_INSERT:
    case 'A':       add(); break;
    case VK_DELETE: removeSong(); break;
    case 'R':       choose(IDM_REPEAT); break;
    case 'B':       choose(IDM_BANK); break;
    case VK_F1:     about(1); break;
    }
}

#ifdef SELFTEST
#include "WPTEST.H"
#endif

/* ---- window --------------------------------------------------------------- */

static void layout(HWND w)
{
    RECT r;
    int u = pnX > 1 ? 2 : 1, small = !pnX, cw, y, i, h = 15, dw, dh, x;

    GetClientRect(w, &r);
    cw = r.right;
    /* the display: five digits, name and state, four meters */
    dw = small ? 9 : 14 * u;
    dh = small ? 16 : 24;
    PnAdd(IDC_GLASS, small ? 1 : 2 * u, 2, cw - (small ? 2 : 4 * u), 38, S_BAR, K_BACK, K_WELL, "", 0);
    for (i = 0; i < 5; i++) {
        x = (small ? 4 : 8 * u) + i * (dw + (small ? 2 : 3 * u)) - (i > 2 ? dw / 2 : i == 2 ? dw / 4 : 0);
        PnAdd(i == 2 ? IDC_COLON : DIGIT(i > 2 ? i - 1 : i), x, small ? 5 : 9, i == 2 ? dw / 2 : dw, dh, S_SEG, K_LIT, K_WELL, i == 2 ? ":" : "0", 0);
    }
    x = small ? 4 : 92 * u;
    meterW = small ? 7 : 11 * u;
    meterGap = small ? 9 : 14 * u;
    meterX = cw - 4 * meterGap - (small ? 2 : 6 * u);
    meterY = small ? 5 : 6;
    meterH = small ? 23 : 29;
    PnAdd(IDC_NAME, small ? 57 : x, 6, small ? meterX - 60 : meterX - x - 6 * u, 12, S_LEFT, K_TEXT, K_WELL, "", 0);
    sayX = x + 2;
    sayY = small ? 31 : 20;
    sayW = small ? cw - 8 : meterX - x - 8 * u;
    sayH = small ? 8 : 11;
    barX = small ? 59 : x + 2;
    barY = small ? 21 : 34;
    barW = meterX - barX - (small ? 3 : 6 * u);
    y = 42;
    if (!small) {
        PnAdd(IDM_LAST, 2 * u, y, 20 * u, h, S_KEY, K_TEXT, K_BACK, "\13", F_BUTTON);
        PnAdd(IDM_PLAY, 24 * u, y, 46 * u, h, S_KEY, K_LIT, K_BACK, "\1Play", F_BUTTON);
        PnAdd(IDM_PAUSE, 72 * u, y, 20 * u, h, S_KEY, K_WARN, K_BACK, "\3", F_BUTTON);
        PnAdd(IDM_STOP, 94 * u, y, 20 * u, h, S_KEY, K_TEXT, K_BACK, "\2", F_BUTTON);
        PnAdd(IDM_NEXT, 116 * u, y, 20 * u, h, S_KEY, K_TEXT, K_BACK, "\14", F_BUTTON);
        PnAdd(IDM_REPEAT, 142 * u, y, 24 * u, h, S_KEY, K_SOFT, K_BACK, "\15", F_BUTTON);
        PnAdd(IDM_BANK, 170 * u, y, 62 * u, h, S_KEY, K_SOFT, K_BACK, "", F_BUTTON);
        PnAdd(IDM_ADD, 238 * u, y, 38 * u, h, S_KEY, K_SOFT, K_BACK, "Add", F_BUTTON);
        PnAdd(IDM_REMOVE, 278 * u, y, cw - 280 * u, h, S_KEY, K_SOFT, K_BACK, "Del", F_BUTTON);
        y += h + 3;
    } else {
        PnAdd(IDM_LAST, 1, y, 18, h, S_KEY, K_TEXT, K_BACK, "\13", F_BUTTON);
        PnAdd(IDM_PLAY, 20, y, 24, h, S_KEY, K_LIT, K_BACK, "\1", F_BUTTON);
        PnAdd(IDM_PAUSE, 45, y, 16, h, S_KEY, K_WARN, K_BACK, "\3", F_BUTTON);
        PnAdd(IDM_STOP, 62, y, 16, h, S_KEY, K_TEXT, K_BACK, "\2", F_BUTTON);
        PnAdd(IDM_NEXT, 79, y, 18, h, S_KEY, K_TEXT, K_BACK, "\14", F_BUTTON);
        PnAdd(IDM_REPEAT, 99, y, 17, h, S_KEY, K_SOFT, K_BACK, "\15", F_BUTTON);
        PnAdd(IDM_ADD, 118, y, 19, h, S_KEY, K_SOFT, K_BACK, "Add", F_BUTTON);
        PnAdd(IDM_REMOVE, 138, y, cw - 139, h, S_KEY, K_SOFT, K_BACK, "Del", F_BUTTON);
        y += h + 3;
    }
    rows = (r.bottom - y) / 10;
    if (rows > ROWS)
        rows = ROWS;
    for (i = 0; i < rows; i++)
        PnAdd(ROW(i), small ? 1 : 2 * u, y + i * 10, cw > 512 ? 504 : cw - (small ? 2 : 4), 10, S_LEFT | S_FIXED, K_LIT, K_BACK, "", F_CELL);
}

LONG FAR PASCAL WndProc(HWND w, unsigned m, WORD a, LONG b)
{
    PAINTSTRUCT ps;
    int i;

    if (opening) {                              /* a file is being read further up the stack */
        if (m == WM_COMMAND) {
            if (a == IDM_STOP)
                cancelled = 1;
            return 0;
        }
        if (m == WM_CLOSE || (m == WM_ENDSESSION && a)) {
            cancelled = closeAfter = 1;
            return 0;
        }
        if (m == WM_QUERYENDSESSION) {
            cancelled = 1;
            return 0;
        }
        if (m == WM_KEYDOWN || m == WM_TIMER)
            return 0;
    }
    switch (m) {
    case WM_CREATE:
        win = w;
        if (!PnStart(w, list, sizeof list / sizeof list[0])) {
            trouble = "Not enough memory. Close another program and try again.";
            return -1;
        }
        layout(w);
        if (!SetTimer(w, 1, 55, NULL)) {
            trouble = "No Windows timer is free. Close another program and try again.";
            return -1;
        }
        say("Enter plays, Ins adds songs");
        show();
        levelsGone = barGone = 1;
        return 0;
    case WM_COMMAND:
        choose(a);
        return 0;
    case WM_INITMENUPOPUP:
        CheckMenuItem((HMENU)a, IDM_REPEAT, repeat ? MF_CHECKED : MF_UNCHECKED);
        EnableMenuItem((HMENU)a, IDM_PAUSE, playing ? MF_ENABLED : MF_GRAYED);
        return 0;
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK:
        i = PnHit((int)LOWORD(b), (int)HIWORD(b)) - ROW(0);
        if (i >= 0 && i < rows && top + i < (int)songs.count) {
            pick(top + i);
            if (m == WM_LBUTTONDBLCLK)
                start(songs.selected);
            return 0;
        }                                       /* no break: buttons */
    case WM_LBUTTONUP:
    case WM_MOUSEMOVE:
        PnMouse(m, b);
        return 0;
    case WM_KEYDOWN:
        key(a);
        return 0;
    case WM_TIMER:
        tick();
#ifdef SELFTEST
        testTick();
#endif
        return 0;
    case MC_NOTIFYMSG:
        if (device && (WORD)b == device) {
            if (a == MC_SUCCESS)
                finished();
            else if (a != MC_SUPERSEDED)
                ended(a == MC_ABORTED ? "Stopped" : "The song could not go on");
        }
        return 0;
    case WM_PAINT:
        BeginPaint(w, &ps);
        if (ps.rcPaint.top < 40) {              /* the glass lies under all of the display */
            levelsGone = barGone = sayWaits = 1;
            ps.rcPaint.left = ps.rcPaint.top = 0;
            ps.rcPaint.right = 32767;
            if (ps.rcPaint.bottom < 40)
                ps.rcPaint.bottom = 40;
        }
        PnMark(&ps.rcPaint);
        EndPaint(w, &ps);
        PnNow(IDC_GLASS);                       /* first, or it would wipe out the title */
        return 0;
    case WM_QUERYENDSESSION:
        return listDone() && !closeSong();
    case WM_ENDSESSION:
        if (a)
            closeSong();
        return 0;
    case WM_CLOSE:
        if (!listDone() || closeSong())
            return 0;
        DestroyWindow(w);
        return 0;
    case WM_DESTROY:
        KillTimer(w, 1);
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
    DWORD drawn = 0;
    int i, n;

    if (previous) {
        w = FindWindow("MiniMCIPlayer", NULL);
        if (w) {
            ShowWindow(w, SW_SHOWNORMAL);
            SetActiveWindow(w);
        }
        return 0;
    }
    if (GetWinFlags() & WF_PMODE)
        return 2;
    instance = inst;
    n = GetModuleFileName(inst, directory, sizeof directory);
    for (i = n - 1; i >= 0 && directory[i] != '\\'; --i)
        ;
    if (i < 0 || i > 125)
        return 3;
    directory[i + 1] = 0;
    RawInit(directory);
    FmtInit(directory);
    FmtSetProgress(progress);
    strcpy(ini, directory);
    strcat(ini, "WINAMP.INI");
    bank = GetPrivateProfileInt("FauxBlaster", "Bank", 0, ini);
    repeat = GetPrivateProfileInt("FauxBlaster", "Repeat", 0, ini) == 1;
    strcpy(text, directory);
    strcat(text, "MCITNDY.DLL");
    module = LoadLibrary(text);
    if (module >= 32) {
        command = (CMD)GetProcAddress(module, (LPSTR)701L);
        midiPump = (PUMP)GetProcAddress(module, (LPSTR)900L);
        midiIdle = (PUMP)GetProcAddress(module, (LPSTR)906L);
        setBank = (BANKSET)GetProcAddress(module, (LPSTR)905L);
        countBanks=(BANKCOUNT)GetProcAddress(module,(LPSTR)907L);
        banks=countBanks&&countBanks()==4?4:2;
        if(bank>=banks)bank=0;
    }
    if (module < 32 || !command || !setBank) {
        MessageBox(NULL, "A sound file is missing or old. Copy the whole kit again and start with GO from DOS.", TITLE, MB_OK | MB_ICONEXCLAMATION);
        if (module >= 32)
            FreeLibrary(module);
        return 1;
    }
    PLLInit(&songs);
    while (*cmd == ' ')
        cmd++;
    if (*cmd && lstrlen(cmd) < 128) {
        lstrcpy(text, cmd);
        PLLAdd(&songs, text);
    }
    loadList();
    if (!saved) {                               /* the first time: the songs of the kit */
        directory[i] = 0;
        addFolder(directory);
        directory[i] = '\\';
    }
    if (songs.count)
        PLLSelect(&songs, 0, 1);
    memset(&wc, 0, sizeof wc);
    wc.style = CS_DBLCLKS;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.hIcon = LoadIcon(inst, "WINAMP");
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = GetStockObject(BLACK_BRUSH);
    n = GetSystemMetrics(SM_CXSCREEN);
    wc.lpszMenuName = n < 320 ? "SMALL" : "WINAMP";
    wc.lpszClassName = "MiniMCIPlayer";
    if (RegisterClass(&wc))
        w = CreateWindow("MiniMCIPlayer", TITLE, WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
                         0, 0, n > 640 ? 640 : n, n < 320 ? 200 : 182, NULL, NULL, inst, NULL);
    else
        w = NULL;
    if (!w) {
        MessageBox(NULL, trouble, TITLE, MB_OK | MB_ICONEXCLAMATION);
        if (held >= 32)
            FreeLibrary(held);
        FreeLibrary(module);
        return 1;
    }
    ShowWindow(w, showHow);
    UpdateWindow(w);
    if (*cmd)
        PostMessage(w, WM_COMMAND, IDM_PLAY, 0L);
    for (;;) {
        if (win && !IsIconic(win) && !opening && (PnWaiting() || sayWaits)) {
            /* A busy song keeps a slow computer in timer messages: the window gets its turn too. */
            if (GetTickCount() - drawn >= 165UL || !PeekMessage(&g, NULL, 0, 0, PM_REMOVE)) {
                drawn = GetTickCount();
                service();
                if (!PnDraw())
                    showStatus();
                if (!held && !PnWaiting() && !sayWaits)
                    hold();
                continue;
            }
            if (g.message == WM_QUIT)
                break;
        } else if (spare && playing && !opening) {
            /* nothing to draw and nothing to answer: prepare some more music */
            if (!PeekMessage(&g, NULL, 0, 0, PM_REMOVE)) {
                spare = midiIdle();
                continue;
            }
            if (g.message == WM_QUIT)
                break;
        } else if (!GetMessage(&g, NULL, 0, 0))
            break;
        TranslateMessage(&g);
        DispatchMessage(&g);
        service();
    }
#ifdef SELFTEST
    testEnd();
#endif
    if (held >= 32)
        FreeLibrary(held);
    FreeLibrary(module);
    return 0;
}
