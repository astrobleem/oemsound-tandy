/* BTTEST.H: Beats Lab checks itself in the test build (BUILD.PY --test), which GO /TEST starts as RAWGUI.EXE.
 * The transport checks are those of BEATLAB/BEATS.C. The log is C:\BEATS.LOG. SPDX-License-Identifier: MIT */
static char testLog[512];                      /* small: at 640x200 every kilobyte counts */
static unsigned testBytes;
static int testStage, failures;
#include "TESTDISK.H"
static DWORD testAt;
static WORD heldAt;

static void testFlush(void)
{
    static int begun;
    HFILE f = begun ? _lopen("C:\\BEATS.LOG", OF_WRITE) : _lcreat("C:\\BEATS.LOG", 0);

    begun = 1;
    _llseek(f, 0L, 2);
    _lwrite(f, testLog, testBytes);
    _lclose(f);
    testBytes = 0;
}

static void check(char *what, int okay)
{
    char line[100];
    unsigned n;

    failures += !okay;
    wsprintf(line, "%s %s\r\n", (LPSTR)(okay ? "PASS" : "FAIL"), (LPSTR)what);
    n = strlen(line);
    if (testBytes + n > sizeof testLog)
        testFlush();
    memcpy(testLog + testBytes, line, n);
    testBytes += n;
}

static void testEnd(void)
{
    check("close releases the transport", !opened && debug && debug(10) == 0);
    testFlush();
    testBytes = wsprintf(testLog, "TOTAL_FAILURES=%d\r\n", failures);
    testFlush();
    ExitWindows(0L, 0);
}

static WORD FAR PASCAL refuse(void) { return 1; }

static void click(int id)
{
    PNCTL *c = PnGet(id);
    LONG at = MAKELONG(c->x + c->w / 2, c->y + c->h / 2);
    SendMessage(win, WM_LBUTTONDOWN, 0, at);
    SendMessage(win, WM_LBUTTONUP, 0, at);
}

/* The first 1500 bursts of every demo as one number. The values are the same for the original
   compiler switches (/Od), so optimizing the engine files changes no note. */
static void testStream(void)
{
    static WORD want[BP_DEMOS] = {59756, 32392, 1189, 23, 56213, 33938};
    BBBURST b;
    BPAT song;
    char line[60];
    WORD sum;
    int d, i, k;
    BYTE *p;

    for (d = 0; d < BP_DEMOS; d++) {
        BPDemo(&song, d);
        BBPrepare(&producer, &song);
        for (i = 0, sum = 0xffff; i < 1500 && BBNext(&producer, &b); i++) {
            for (k = b.count; k < 16; k++)
                b.data[k] = 0;
            for (k = 0, p = (BYTE *)&b; k < sizeof b; k++)
                sum = (WORD)((sum << 5 | sum >> 11) + p[k]);
        }
        wsprintf(line, "stream of demo %d: %d bursts, %u", d, i, sum);
        check(line, i > 0 && sum == want[d]);
    }
    producerReady = 0;
}

static void testSong(void)
{
    static BPAT kept;
    FXPATCH fx;
    char path[144];
    DWORD sum;
    RECT r;
    int i, l, fits = 1;

    GetClientRect(win, &r);
    for (i = 0; i < sizeof list / sizeof list[0] && list[i].id; i++)
        fits = fits && list[i].x >= 0 && list[i].x + list[i].w <= r.right && list[i].y + list[i].h <= sayY;
    check("every control is inside the window", fits && sayY + 8 <= r.bottom);
    for (i = 0; i < BP_DEMOS; i++) {
        demo(i);
        check("demo is valid", BPValid(&pat));
    }
    demo(3);
    kept = pat;
    setFile("NATIVE.BTS");
    named = 1;
    check("save", saveSong(0) && !dirty);
    strcpy(path, file);
    sum = fileSum(path);
    pat.tempo += 10;
    dirty = 1;
    check("the disk is full", fillDisk());
    check("a failed save says so", !saveSong(0) && dirty);
    freeDisk();
    check("and keeps the old file", sum && fileSum(path) == sum);
    pat = kept;
    check("with room again it saves", saveSong(0) && !dirty && fileSum(path) == sum);
    go(4, 0);
    pitch(1);
    check("pitch up changes lane 5", (int)pat.note[4][0] == (int)kept.note[4][0] + 1 && dirty);
    command(win, IDM_UNDO);
    check("undo", !memcmp(&kept, &pat, sizeof pat));
    setFile("NATIVE.BTS");
    strcpy(path, file);
    pat.note[4][0] = 0;
    check("open brings the song back", openSong(path) && !memcmp(&kept, &pat, sizeof pat));
    strcpy(path + strlen(path) - 3, "MML");
    remove(path);
    check("MML export", exportMML(path) && !exportMML(path));
    check("MML to the clipboard", copyMML());
    view();
    check("MML view", mmlView && IsWindowVisible(mmlEdit));
    view();
    check("grid view", !mmlView && !IsWindowVisible(mmlEdit));
    go(0, 0);
    SendMessage(win, WM_KEYDOWN, VK_LEFT, 0L);
    check("left goes round", column == 7);
    SendMessage(win, WM_KEYDOWN, VK_UP, 0L);
    check("up goes round to the speaker lane", lane == 4);
    l = pat.note[4][0];
    click(PAD(4, 0));
    check("a click clears a pad", l && !pat.note[4][0] && lane == 4 && column == 0);
    click(PAD(4, 0));
    check("a click sets a pad", pat.note[4][0] == plainNote[4]);
    go(3, 0);
    pat.note[3][0] = 36;
    pitch(1);
    check("drums: kick, then snare", pat.note[3][0] == 38);
    l = pat.tempo;
    click(IDM_FASTER);
    check("the tempo button", (int)pat.tempo == l + 10);
    strcpy(path, appdir);
    strcat(path, "IMPORT.FXP");
    FXPreset(&fx, 0);
    remove(path);
    check("effect file", !FXSave(&fx, path, 0));
    go(1, 3);
    check("effect import", importFX(path) && pat.loaded[1] && pat.trigger[1][3] && pat.note[1][3] == 60);
    go(3, 3);
    check("a tone effect is refused on the drum lane", !importFX(path));
    setFile("FXSAVE.BTS");
    named = 1;
    check("save with an effect inside", saveSong(0));
    kept = pat;
    remove(path);
    pat.patch[1].v[FX_PITCH] = 100;
    strcpy(path, file);
    check("the effect comes from the song file", openSong(path) && !memcmp(&kept, &pat, sizeof pat));
    click(IDM_MUTE);
    check("mute", muted == 1 << lane);
    click(IDM_MUTE);
}

static void testTick(void)
{
    DWORD now = GetTickCount(), until;
    WORD sent, spins;
    ZERO real;
    int i;
    static int busy;

    if (busy)
        return;
    busy = 1;
    if (!testStage) {
        testStream();
        testSong();
        demo(5);
        play();
        check("preparation starts", preparing && opened);
        stop();
        servicePreparation();
        check("preparation can be cancelled", !preparing && !playing && !opened && !debug(10));
        play();
        testAt = 0;
        testStage = 1;
    } else if (testStage == 1) {
        if (preparing)
            goto out;
        if (!testAt) {
            check("the effects demo plays", playing && opened);
            check("the queue is well filled", debug(0) >= 100);
            check("speaker lease", debug(31));
            testAt = now;
        }
        if (now - testAt < 6500UL)
            goto out;
        check("the clock was rebased", rebases > 0);
        sent = debug(2);
        spins = 0;
        until = clockFn() + 417613UL;
        while ((LONG)(clockFn() - until) < 0 && !debug(6) && ++spins < 60000U)
            ;
        check("sound goes on without the window", debug(2) > sent && !debug(6));
        pauseSound();
        heldAt = debug(2);
        check("pause stops the clock", paused && !debug(20));
        testAt = GetTickCount();
        testStage = 2;
    } else if (testStage == 2 && now - testAt > 350UL) {
        check("pause keeps the place", paused && debug(2) == heldAt);
        pauseSound();
        check("resume", !paused && playing);
        testAt = now;
        testStage = 3;
    } else if (testStage == 3 && now - testAt > 500UL) {
        stop();
        check("stop releases the transport", !opened && !debug(10) && !debug(9) && !debug(31));
        play();
        servicePreparation();
        servicePreparation();
        check("two batches are waiting", preparing && debug(0) == 2 * BB_BATCH);
        real = closeFn;
        closeFn = refuse;
        check("cancel while the driver is still closing", !stop() && !preparing && opened);
        servicePreparation();
        check("a cancelled song never starts", !preparing && !playing && opened && !debug(20));
        closeFn = real;
        stop();
        check("then it closes", !preparing && !playing && !opened && !debug(10));
        play();
        for (i = 0; i < (int)(BB_PREFILL / BB_BATCH); i++)
            servicePreparation();
        check("full queue before the clock starts", preparing && prepSettled && debug(0) == BB_PREFILL && !debug(20));
        stop();
        servicePreparation();
        check("cancel at the last moment", !preparing && !playing && !opened && !debug(10));
        play();
        SendMessage(win, WM_ACTIVATE, 0, 0L);
        check("leaving the window releases the sound", !playing && !preparing && !opened && !debug(10));
        play();
        check("close during preparation", preparing && opened);
        dirty = 0;
        PostMessage(win, WM_CLOSE, 0, 0L);
        testStage = 4;
    }
out:
    busy = 0;
}
