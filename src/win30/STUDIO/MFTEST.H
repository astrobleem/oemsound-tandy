/* MFTEST.H: MML Fiddle checks itself in the test build (BUILD.PY --test). The checks come from the
 * published Fiddle. The log is C:\MMLFIDL.LOG. */
static char testLog[3072];
static unsigned testBytes;
static int testStage, failures;
#include "TESTDISK.H"
static DWORD testAt;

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

static void testEnd(void)
{
    char line[40];
    HFILE f = _lcreat("C:\\MMLFIDL.LOG", 0);

    check("no owner at the end", !opened && debug && !debug(1));
    wsprintf(line, "TOTAL_FAILURES=%d\r\n", failures);
    _lwrite(f, testLog, testBytes);
    _lwrite(f, line, strlen(line));
    _lclose(f);
    ExitWindows(0L, 0);
}

static void testFile(char *name, char *text, int bytes)
{
    HFILE f = _lcreat(name, 0);
    int i;
    for (i = 0; i < bytes; i += strlen(text))
        _lwrite(f, text, strlen(text));
    _lclose(f);
}

static void testTick(void)
{
    static int busy;
    static char five[] = "MML3\r\n[A]\r\nC2\r\n[B]\r\nE2\r\n[C]\r\nG2\r\n[N]\r\nN38/4 R4\r\n[P]\r\nC8 C8 D4\r\n";
    static char path[144];
    DWORD now = GetTickCount(), sum;

    if (busy)
        return;
    busy = 1;
    if (testStage == 0 && now - testAt > 500UL) {
        strcpy(path, appdir);
        strcat(path, "ROUND.MML");
        strcpy(file, path);
        named = 1;
        setText(demo);
        check("save", saveScore(0) && !dirty);
        setText("[A]\r\nR4\r\n");
        check("open", openScore(path));
        GetWindowText(editor, source, sizeof source);
        check("every letter came back", !strcmp(source, demo));
        check("save again over the old file", saveScore(0) && openScore(path));
        sum = fileSum(path);
        setText("[A]\r\nR4\r\n");
        dirty = 1;
        check("the disk is full", fillDisk());
        check("a failed save says so", !saveScore(0) && dirty);
        freeDisk();
        check("and keeps the old file", sum && fileSum(path) == sum && openScore(path));
        choosePart(1);
        check("part B", selected == 1);
        choosePart(3);
        check("part N has no sound list", selected == 3);
        choosePart(0);
        setText("[A]\r\nO1 C\r\n");
        play();
        check("a mistake is found before any sound", !opened && !playing && error.line == 2);
        testFile("C:\\ASCII.MML", "[A]\r\nC \201\r\n", 5);
        check("a file with foreign letters is refused", !openScore("C:\\ASCII.MML"));
        testFile("C:\\LONG.MML", "R4 R4 R4 R4\r\n", 8200);
        check("a file that is too long is refused", !openScore("C:\\LONG.MML"));
        check("a missing file is refused", !openScore("C:\\MISSING.MML") && !opened);
        setText(demo);
        play();
        play();
        check("play twice", opened && playing && duration == 2250UL);
        stop();
        stop();
        check("stop twice is silent", !opened && debug(0) == 0 && debug(1) == 0);
        check("another program has the sound", OpenSound() >= 0);
        play();
        check("then Fiddle waits", !opened && !playing);
        CloseSound();
        play();
        check("and plays when it is free", opened && playing);
        testAt = now;
        testStage = 1;
    } else if (testStage == 1 && finishedCount) {
        check("the song ends by itself in silence", !playing && !opened && sent > 0 && debug(0) == 0);
        setText(five);
        play();
        check("part P asks for the speaker first", !playing && !opened);
        pitOn = 1;
        play();
        check("five voices", playing && opened && debug(0) == 31);
        testAt = now;
        testStage = 2;
    } else if (testStage == 2 && now - testAt > 175UL) {
        SendMessage(win, WM_ACTIVATE, 0, 0L);
        check("leaving the window releases everything", !playing && !opened && debug(0) == 0 && debug(1) == 0);
        play();
        check("closing while it plays", playing);
        dirty = 0;
        PostMessage(win, WM_CLOSE, 0, 0L);
        testStage = 3;
    }
    busy = 0;
}
