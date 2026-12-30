/* WPTEST.H: Winamp checks itself in the test build (BUILD.PY --test). It plays the songs that lie
 * beside it: DEMO.MID, SHORT.VGM, PLUCK.TND and CHIME.SND. The log is C:\MINIPLAY.LOG. */
static char testLog[3072];
static unsigned testBytes;
static int testStage, failures;
#include "TESTDISK.H"
static DWORD testAt, testPlace;

static void check(char *what, int okay)
{
    char line[100];
    unsigned n;

    failures += !okay;
    wsprintf(line, "%s %s\r\n", (LPSTR)(okay ? "PASS" : "FAIL"), (LPSTR)what);
    n = strlen(line);
    if (testBytes + n < sizeof testLog) {
        memcpy(testLog + testBytes, line, n);
        testBytes += n;
    }
}

static WORD chip(WORD what)                     /* RAWCLK reports: 1 is active */
{
    HMODULE raw = GetModuleHandle("RAWCLK");
    ONE ask = raw ? (ONE)GetProcAddress(raw, (LPSTR)6L) : NULL;
    return ask ? ask(what) : 0;
}

static int find(char *name)
{
    int i;
    for (i = 0; i < (int)songs.count; i++)
        if (!lstrcmpi(leaf(PLLGet(&songs, i)), name))
            return i;
    return -1;
}

static DWORD place(void)
{
    if (formatKind)
        return FmtPosition();
    if (rawKind)
        return RawPosition();
    st.item = MC_POSITION;
    return device && !command(device, MC_STATUS, MC_ITEM, (DWORD)(LPVOID)&st) ? st.result : 0L;
}

/* The list must survive a disk that is full, and a power cut between the two renames. */
static void testSaving(void)
{
    static char list[144], spare[144], temp[144];
    char song[128];
    DWORD sum;
    int i, count = songs.count;

    strcpy(list, directory);
    strcat(list, "WINAMP.M3U");
    strcpy(spare, directory);
    strcat(spare, "WINAMP.$BK");
    strcpy(temp, directory);
    strcat(temp, "WINAMP.$$$");
    listChanged = 1;
    check("the list is saved", saveList() && !listChanged);
    sum = fileSum(list);
    /* The new list needs more room than the old one gives back. */
    for (i = 0; songs.count < PLL_CAPACITY && i < 40; i++) {
        memset(song, 'X', 120);
        wsprintf(song + 110, "\\S%d.MID", i);
        memcpy(song, "C:\\", 3);
        PLLAdd(&songs, song);
    }
    listChanged = 1;
    check("the disk is full", fillDisk());
    check("a failed save says so", !saveList() && listChanged);
    check("and keeps the old list", sum && fileSum(list) == sum);
    check("and leaves nothing behind", !fileSum(temp) && !fileSum(spare));
    freeDisk();
    check("with room again the new list is saved", saveList() && !listChanged && fileSum(list) && fileSum(list) != sum);
    check("without leftovers", !fileSum(temp) && !fileSum(spare));
    while ((int)songs.count > count)
        PLLRemove(&songs, songs.count - 1, rows);
    listChanged = 1;
    check("and the old one again", saveList() && fileSum(list) == sum);
    rename(list, spare);
    PLLClear(&songs);
    loadList();
    check("an interrupted save is repaired", (int)songs.count == count && fileSum(list) == sum && !fileSum(spare));
}

static int testWrite(char *path, char *what)
{
    HFILE f = _lcreat(path, 0);
    int n = strlen(what), okay;

    if (f == HFILE_ERROR)
        return 0;
    okay = (int)_lwrite(f, what, n) == n;
    return _lclose(f) != HFILE_ERROR && okay;
}

/* Lists as other programs write them. C:\A.MID is shorter than the folder of the kit, and in the
 * line before it a # stands just where that folder ends. */
static void testReading(void)
{
    static char list[144], sharp[144];
    int count = songs.count, i;

    strcpy(list, directory);
    strcat(list, "WINAMP.M3U");
    strcpy(sharp, directory);
    strcat(sharp, "#1.MID");
    testWrite("C:\\A.MID", "x");
    testWrite("C:\\B.MID", "x");
    testWrite(sharp, "x");
    wsprintf(text, "#EXTM3U\r\n%s\r\nC:\\A.MID\r\nDEMO.MID\r\n#DEMO.MID\r\nC:\\B.MID", (LPSTR)sharp);
    check("a list from elsewhere", testWrite(list, text));
    PLLClear(&songs);
    loadList();
    check("a short full path is read", find("A.MID") >= 0);
    check("a last line without an end is read", find("B.MID") >= 0);
    check("a song called #1.MID is no comment", find("#1.MID") == 0);
    check("comments are", songs.count == 4);
    listChanged = 1;
    i = saveList();
    PLLClear(&songs);
    loadList();
    check("all of them come back", i && songs.count == 4 && find("#1.MID") == 0 && find("B.MID") == 3);
    remove("C:\\A.MID");
    remove("C:\\B.MID");
    remove(sharp);
    testWrite(list, "DEMO.MID\r\nSTREAM.MID\r\nSHORT.VGM\r\nPLUCK.TND\r\nCHIME.SND\r\n");
    PLLClear(&songs);
    loadList();
    check("the kit's list again", (int)songs.count == count);
}

static void testEnd(void)
{
    char line[80], path[144];
    HFILE f;
    int n;

    strcpy(path, directory);
    strcat(path, "WINAMP.M3U");
    f = _lopen(path, OF_READ);
    n = f == HFILE_ERROR ? 0 : (int)_lread(f, line, 8);
    if (n)
        _lclose(f);
    line[8] = 0;
    check("the list was saved with plain names", n == 8 && !strcmp(line, "DEMO.MID"));
    check("nothing sounds at the end", !chip(1) && !playing && !device);
    wsprintf(line, "TOTAL_FAILURES=%d\r\n", failures);
    f = _lcreat("C:\\MINIPLAY.LOG", 0);
    _lwrite(f, testLog, testBytes);
    _lwrite(f, line, strlen(line));
    _lclose(f);
    ExitWindows(0L, 0);
}

static void testTick(void)
{
    static int busy;
    DWORD now_ = GetTickCount();

    if (busy || opening || now_ - testAt < 1500UL || (closing && now_ - testAt < 9000UL))
        return;
    busy = 1;
    switch (testStage++) {
    case 0:
        check("the kit's songs are in the list", find("DEMO.MID") == 0 && find("SHORT.VGM") > 0 && find("PLUCK.TND") > 0 && find("CHIME.SND") > 0);
        check("starts silent", !chip(1) && !playing);
        check("another program has the sound", OpenSound() >= 0);
        start(0);
        check("then Winamp waits", !playing);
        CloseSound();
        start(0);
        check("MIDI plays", playing && device && length > 30000UL && length < 31000UL);
        break;
    case 1:
        testPlace = place();
        check("the clock runs", testPlace > 700UL && testPlace < 3000UL && chip(1));
        pauseSong();
        check("pause", paused);
        testPlace = place();
        break;
    case 2:
        check("nothing moves meanwhile", place() - testPlace < 120UL);
        pauseSong();
        check("and on", !paused && playing);
        break;
    case 3:
        check("the song goes on from there", place() > testPlace + 700UL && place() < testPlace + 3000UL);
        ended("Stopped");                       /* the driver may take a moment to close */
        break;
    case 4:
        start(find("SHORT.VGM"));               /* one second long */
        check("VGM plays", playing && formatKind == 3);
        pauseSong();
        check("VGM pauses", paused);
        break;
    case 5:
        check("and waits", playing && paused && formatKind == 3 && place() < 1000UL);
        pauseSong();
        start(find("PLUCK.TND"));
        break;
    case 6:
        check("a TND song plays, or has just ended", (playing && rawKind) || now != find("PLUCK.TND"));
        repeat = 0;
        now = 0;
        PLLSelect(&songs, 0, rows);
        start(find("SHORT.VGM"));
        testPlace = find("SHORT.VGM");
        break;
    case 7:                                     /* one second long: then the next one follows by itself */
    case 8:
    case 9:
    case 10:
    case 11:
        if (now <= (int)testPlace && testStage < 12)
            break;
        testStage = 12;
        check("the next song follows by itself", now > (int)testPlace);
        start(0);
        break;
    case 12:
        step(-1);
        check("before the first comes the last", (now == (int)songs.count - 1 || wantSong == (int)songs.count - 1));
        break;
    case 13:
        ended("Stopped");
        break;
    case 14:
        check("stop is silent", !playing && !chip(1) && !device);
        testSaving();
        testReading();
        InvalidateRect(win, NULL, 0);
        UpdateWindow(win);
        check("the display is painted before its title", !PnGet(IDC_GLASS)->dirty && PnGet(IDC_NAME)->dirty);
        listChanged = 1;
        PostMessage(win, WM_CLOSE, 0, 0L);
        break;
    }
    testAt = GetTickCount();
    busy = 0;
}
