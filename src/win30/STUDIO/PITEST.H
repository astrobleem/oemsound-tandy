/* PITEST.H: Mini Piano checks itself in the test build (BUILD.PY --test). The checks come from the
 * published piano. The log is C:\MINIPIAN.LOG. */
static char testLog[3072];
static unsigned testBytes;
static int testStage, failures;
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
    HFILE f = _lcreat("C:\\MINIPIAN.LOG", 0);

    check("no owner at the end", !opened && !pit.note && debug && !debug(1));
    wsprintf(line, "TOTAL_FAILURES=%d\r\n", failures);
    _lwrite(f, testLog, testBytes);
    _lwrite(f, line, strlen(line));
    _lclose(f);
    ExitWindows(0L, 0);
}

static void kd(unsigned scan, int again) { SendMessage(win, WM_KEYDOWN, 0, 1L | ((DWORD)scan << 16) | (again ? 0x40000000L : 0L)); }
static void ku(unsigned scan) { SendMessage(win, WM_KEYUP, 0, 1L | ((DWORD)scan << 16) | 0xc0000000L); }
static LONG on(int i) { PNCTL *c = PnGet(KEYCAP(i)); return MAKELONG(c->x + c->w / 2, c->y + c->h / 2); }

static void testTick(void)
{
    static int busy;
    int i;

    if (busy || GetTickCount() - testAt < 400UL)
        return;
    busy = 1;
    switch (testStage++) {
    case 0:
        active = 1;
        check("starts silent", !opened && !state.held);
        kd(0x1e, 0);
        check("A sounds C4", opened && state.source[0] == 60 && debug(4) == 60 && debug(0) == 1);
        check("the chosen sound reached the driver", debug(32) == (WORD)(sound * 16));
        kd(0x1e, 1);
        check("a repeated key changes nothing", state.held == 1);
        SendMessage(win, WM_LBUTTONDOWN, MK_LBUTTON, on(0));
        check("mouse and key share a note", state.held == 2 && state.refs[60] == 2 && debug(0) == 1);
        ku(0x1e);
        check("the mouse still holds it", state.held == 1 && debug(0) == 1);
        SendMessage(win, WM_MOUSEMOVE, MK_LBUTTON, on(3));
        check("sliding plays D sharp", state.source[PI_MOUSE] == 63 && debug(4) == 63);
        SendMessage(win, WM_LBUTTONUP, 0, on(3));
        check("letting go releases the driver", !opened && !state.held && GetCapture() != win);
        break;
    case 1:
        kd(0x1e, 0);
        kd(0x20, 0);
        kd(0x22, 0);
        check("three voices", debug(0) == 7);
        check("the chord has a name", strstr(status, "C4 E4 G4   C") != NULL);
        kd(0x25, 0);
        check("a fourth note takes the oldest voice", debug(0) == 7 && debug(4) == 72);
        ku(0x1e);
        ku(0x20);
        ku(0x22);
        ku(0x25);
        check("all released", !opened && !state.held);
        kd(0x1e, 0);
        SendMessage(win, WM_COMMAND, IDM_HIGHER, 0L);
        check("a new octave starts silent", state.octave == 5 && !opened && !state.held);
        SendMessage(win, WM_COMMAND, IDM_LOWER, 0L);
        for (i = 0; i < 8; i++)
            SendMessage(win, WM_COMMAND, IDM_NEXTSOUND, 0L);
        check("the sounds go round", sound == 0);
        break;
    case 2:
        choose(IDM_SPEAKER);
        check("speaker voice", pitOn && pit.proc);
        kd(0x1e, 0);
        kd(0x20, 0);
        kd(0x22, 0);
        check("three notes stay on the chip", debug(0) == 7 && !pit.note);
        kd(0x25, 0);
        check("the fourth is on the speaker", debug(0) == 7 && pit.note == 60);
        SendMessage(win, WM_KILLFOCUS, 0, 0L);
        check("leaving the window releases everything", !pit.note && !opened && !state.held);
        choose(IDM_SPEAKER);
        check("speaker off", !pitOn);
        break;
    case 3:
        choose(IDM_RECORD);
        kd(0x1e, 0);
        ku(0x1e);
        kd(0x20, 0);
        ku(0x20);
        choose(IDM_RECORD);
        check("four events on the tape", taped == 4 && !taping);
        choose(IDM_REPLAY);
        runTape();
        check("the tape plays", !replay || replayAt > 0);
        break;
    case 4:
        check("and ends in silence", !replay && !opened && !state.held);
        kd(0x1e, 0);
        SendMessage(win, WM_KEYDOWN, VK_ESCAPE, 0L);
        check("Esc", !opened && !state.held);
        kd(0x1e, 0);
        PostMessage(win, WM_CLOSE, 0, 0L);
        break;
    }
    testAt = GetTickCount();
    busy = 0;
}
