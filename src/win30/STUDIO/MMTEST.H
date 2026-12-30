/* MMTEST.H: MiniMIDI checks itself in the test build (BUILD.PY --test). It writes the small file
 * that it plays. The log is C:\MINIMIDI.LOG. */
static char testLog[3072];
static unsigned testBytes;
static int testStage, failures;
static DWORD testAt;
/* 120 beats a minute, 96 ticks: E2 (too low) on channel 1, G4 on 2, a kick, C4 on 16; then C8, and
 * channel 3 gets its first instrument */
static BYTE song[] = {'M','T','h','d', 0,0,0,6, 0,0, 0,1, 0,96, 'M','T','r','k', 0,0,0,58,
    0,0xc0,32, 0,0xc1,16, 0,0x90,40,100, 0,0x91,67,100, 0,0x99,36,100, 0,0x9f,60,100,
    96,0x80,40,0, 0,0x81,67,0, 0,0x89,36,0, 0,0x8f,60,0,
    0,0xc2,80, 0,0x90,108,100, 96,0x80,108,0, 0,0xb0,7,100, 0,0xff,0x2f,0};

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

static int silent(void) { return !opened && !playing && debug(0) == 0 && debug(1) == 0; }

static void testEnd(void)
{
    char line[40];
    HFILE f = _lcreat("C:\\MINIMIDI.LOG", 0);

    check("no owner at the end", silent());
    wsprintf(line, "TOTAL_FAILURES=%d\r\n", failures);
    _lwrite(f, testLog, testBytes);
    _lwrite(f, line, strlen(line));
    _lclose(f);
    ExitWindows(0L, 0);
}

static void put(char *name, BYTE *data, int n)
{
    HFILE f = _lcreat(name, 0);
    _lwrite(f, (LPSTR)data, n);
    _lclose(f);
}

static void testTick(void)
{
    static int busy;
    DWORD now = GetTickCount();
    int c;

    if (busy)
        return;
    busy = 1;
    switch (testStage) {
    case 0:
        if (now - testAt < 500UL)
            break;
        check("starts silent", silent());
        song[21] = (BYTE)(sizeof song - 22);
        put("C:\\TEST.MID", song, sizeof song);
        put("C:\\BAD.MID", song, sizeof song - 9);
        openFile("C:\\MISSING.MID");
        play();
        check("a missing file plays nothing", silent() && !loaded);
        openFile("C:\\BAD.MID");
        play();
        check("a damaged file plays nothing", silent() && !loaded);
        openFile("C:\\TEST.MID");
        play();
        check("the song starts", playing && opened && duration == 1000UL);
        check("E2 moves up an octave, G4 stays", debug(0) == 15 && ((debug(4) == 52 && debug(5) == 67) || (debug(4) == 67 && debug(5) == 52)));
        check("channel 16 is a tone without the speaker", debug(6) == 60);
        check("four lamps", lit[0] == 1 && lit[1] == 1 && lit[9] == 1 && lit[15] == 1);
        channel(1, 0);
        check("switching a channel off silences it now", !(debug(4) == 67 || debug(5) == 67) && !lit[1] && muted[1]);
        play();
        check("pause is silent", paused && debug(0) == 0 && opened);
        testStage = 1;
        testAt = now;
        break;
    case 1:
        if (now - testAt < 1300UL)
            break;
        check("the song waits", playing && paused);
        play();
        check("and goes on where it was", !paused && position < 500UL);
        seek(600UL);
        check("moving ahead keeps the instruments", playing && position == 600UL && debug(32) == 32 && debug(33) == 16 && debug(34) == 80);
        seek(0UL);
        check("back to the start", playing && position == 0UL);
        pump(GetTickCount());
        check("which sounds again", debug(0) != 0);
        check("with the instruments of the start", debug(32) == 32 && debug(33) == 16 && debug(34) == 0);
        fold = 0;
        again = 1;
        finished = 0;
        seek(duration);
        pump(GetTickCount());                   /* starts over */
        pump(GetTickCount());                   /* and plays the first notes */
        check("so does repeat", finished == 1 && playing && debug(32) == 32 && debug(33) == 16 && debug(34) == 0);
        finished = 0;
        testStage = 2;
        testAt = now;
        break;
    case 2:
        if (finished < 2 && now - testAt < 6000UL)
            break;
        check("repeat plays it twice and goes on", finished >= 2 && playing);
        again = 0;
        testStage = 3;
        testAt = now;
        break;
    case 3:
        if (playing && now - testAt < 4000UL)
            break;
        check("then it ends in silence", silent() && loaded);
        check("without octaves the low and the high note are left out", skipped >= 2);
        fold = 1;
        channel(9, 1);
        check("one channel alone", !muted[9] && muted[0] && muted[15]);
        channel(9, 1);
        for (c = 0; c < 16 && !muted[c]; c++)
            ;
        check("the same again brings all back", c == 16);
        choose(IDM_SPEAKER);
        play();
        check("the speaker plays channel 16", debug(0) & 16 && debug(20) == 60);
        SendMessage(win, WM_ACTIVATE, 0, 0L);
        check("leaving the window frees the speaker", silent());
        choose(IDM_SPEAKER);
        check("another program has the sound", OpenSound() >= 0);
        play();
        check("then MiniMIDI waits", silent());
        CloseSound();
        play();
        SendMessage(win, WM_KEYDOWN, VK_ESCAPE, 0L);
        check("Esc", silent());
        play();
        check("closing while it plays", playing);
        PostMessage(win, WM_CLOSE, 0, 0L);
        testStage = 4;
        break;
    }
    busy = 0;
}
