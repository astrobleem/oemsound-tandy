/* WPTEST.H: Winamp checks itself in the test build (BUILD.PY --test). It plays the songs that lie
 * beside it: DEMO.MID, SHORT.VGM, PLUCK.TND and CHIME.SND. The log is C:\MINIPLAY.LOG. */
static char testLog[3072];
static unsigned testBytes;
static int testStage, failures;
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
        listChanged = 1;
        PostMessage(win, WM_CLOSE, 0, 0L);
        break;
    }
    testAt = GetTickCount();
    busy = 0;
}
