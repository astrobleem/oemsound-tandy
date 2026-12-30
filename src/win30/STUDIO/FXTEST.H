/* FXTEST.H: Effects Lab checks itself in the test build (BUILD.PY --test), which GOFX /TEST starts as
 * RAWGUI.EXE. The transport checks are those of EFFECTS/EFFECTS.C. The log is C:\EFFECTS.LOG.
 * SPDX-License-Identifier: MIT */
static char testLog[3072];
static unsigned testBytes;
static int testStage, failures;
#include "TESTDISK.H"
static DWORD testAt;
static WORD heldAt;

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
    HFILE f = _lcreat("C:\\EFFECTS.LOG", 0);

    check("close releases the transport", !opened && debugFn && debugFn(10) == 0);
    wsprintf(line, "TOTAL_FAILURES=%d\r\n", failures);
    _lwrite(f, testLog, testBytes);
    _lwrite(f, line, strlen(line));
    _lclose(f);
    ExitWindows(0L, 0);
}

static void click(int id, int part)             /* part: sixteenths of the width */
{
    PNCTL *c = PnGet(id);
    LONG at = MAKELONG(c->x + (int)((long)(c->w - 1) * part / 16), c->y + c->h / 2);
    SendMessage(win, WM_LBUTTONDOWN, 0, at);
    SendMessage(win, WM_LBUTTONUP, 0, at);
}

static void testPatch(void)
{
    static FXPATCH kept;
    char path[144];
    DWORD sum;
    RECT r;
    int i, fits = 1, v;

    GetClientRect(win, &r);
    for (i = 0; i < sizeof list / sizeof list[0] && list[i].id; i++)
        fits = fits && list[i].x >= 0 && list[i].x + list[i].w <= r.right && list[i].y + list[i].h <= sayY;
    check("every control is inside the window", fits && sayY + 8 <= r.bottom && scH >= 24);
    for (i = 0; i < 5; i++) {
        click(IDM_PRESET + i, 8);
        check("preset compiles", compile());
    }
    click(IDM_PRESET + 1, 8);
    check("preset button", patch.v[FX_PITCH] == 2200);
    for (i = 0; i < FIELDS; i++) {

        patch.v[i] = low[i];
        v = FXValid(&patch);
        patch.v[i] = high[i];
        v = v && FXValid(&patch);
        patch.v[i] = high[i] + 1;
        check("slider limits are the engine's", v && !FXValid(&patch));
        patch.v[i] = low[i] < 1 ? 1 : 100;
    }
    FXPreset(&patch, 1);
    patch.v[FX_HOLD] = 80;
    patch.v[FX_RELEASE] = 30;
    compiled = 0;
    kept = patch;
    strcpy(file, appdir);
    strcat(file, "NATIVE.FXP");
    named = 1;
    check("save", savePatch(0) && !dirty);
    strcpy(path, file);
    sum = fileSum(path);
    patch.v[FX_PITCH] = 300;
    dirty = 1;
    check("the disk is full", fillDisk());
    check("a failed save says so", !savePatch(0) && dirty);
    freeDisk();
    check("and keeps the old file", sum && fileSum(path) == sum);
    patch = kept;
    check("with room again it saves", savePatch(0) && !dirty && fileSum(path) == sum);
    patch.v[FX_PITCH] = 200;
    strcpy(path, file);
    check("open brings the effect back", openPatch(path) && !memcmp(&patch, &kept, sizeof patch));
    strcpy(path + strlen(path) - 3, "H");
    remove(path);
    check("C header", exportHeader(path) && !exportHeader(path));
    choose(FX_SLIDE);
    SendMessage(win, WM_KEYDOWN, VK_RIGHT, 0L);
    check("a key moves the slider", patch.v[FX_SLIDE] == kept.v[FX_SLIDE] + 100 && wantPlay);
    command(win, IDM_UNDO);
    check("undo", !memcmp(&patch, &kept, sizeof patch));
    click(SLIDE(FX_LEVEL), 16);
    check("the last pixel is full volume", patch.v[FX_LEVEL] == 0 && selected == FX_LEVEL);
    click(SLIDE(FX_HOLD), 0);
    check("the left end is the lowest value", patch.v[FX_HOLD] == low[FX_HOLD]);
    v = patch.v[FX_TARGET];
    click(IDM_TARGET, 8);
    check("speaker button", patch.v[FX_TARGET] == !v && !FXEnabled(&patch, FX_LEVEL));
    patch = kept;
    compiled = dirty = wantPlay = 0;
}

static void testTick(void)
{
    static int busy;
    DWORD now = GetTickCount();

    if (busy)
        return;
    busy = 1;
    if (!testStage) {
        testPatch();
        check("the effect plays", play() && opened);
        testAt = now = GetTickCount();
        testStage = 1;
    } else if (testStage == 1 && now - testAt > 200UL) {
        pauseSound();
        heldAt = debugFn(2);
        check("pause stops the clock", paused && !debugFn(20));
        testAt = now;
        testStage = 2;
    } else if (testStage == 2 && now - testAt > 300UL) {
        check("pause keeps the place", paused && playing && debugFn(2) == heldAt);
        pauseSound();
        check("resume", !paused && playing);
        testAt = now;
        testStage = 3;
    } else if (testStage == 3 && now - testAt > 250UL) {
        check("stop", stop() && !opened && !debugFn(10));
        patch.v[FX_TARGET] = 1;
        patch.v[FX_HOLD] = 80;
        compiled = 0;
        check("speaker plays", play() && !statusFn());
        testAt = now;
        testStage = 4;
    } else if (testStage == 4 && now - testAt > 200UL) {
        check("speaker is routed", debugFn(29) >= 151 && debugFn(31));
        pauseSound();
        check("speaker pause stops the clock", paused && !debugFn(20));
        testAt = now;
        testStage = 5;
    } else if (testStage == 5 && now - testAt > 1500UL) {
        check("speaker stop releases", stop() && !debugFn(10) && !debugFn(31));
        patch.v[FX_TARGET] = 0;
        compiled = 0;
        play();
        SendMessage(win, WM_ACTIVATE, 0, 0L);
        check("leaving the window releases the sound", !opened && !playing);
        play();
        dirty = 0;
        PostMessage(win, WM_CLOSE, 0, 0L);
        testStage = 6;
    }
    busy = 0;
}
