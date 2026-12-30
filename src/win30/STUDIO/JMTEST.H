/* JMTEST.H: JoyMIDI checks itself in the test build (BUILD.PY --test). Made-up readings go through
 * the real decoder, set-up and playing rules; the checks come from the published JoyMIDI. The log is
 * C:\JOYMIDI.LOG. */
static char testLog[4096];
static unsigned testBytes;
static int testStage, failures;
static DWORD testAt, simTime = 100000UL;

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

static int silent(void) { return !opened && !state.armed && !pit.note && debug(0) == 0 && debug(1) == 0; }

static void testEnd(void)
{
    char line[40];
    HFILE f = _lcreat("C:\\JOYMIDI.LOG", 0);

    check("no owner at the end", silent());
    wsprintf(line, "TOTAL_FAILURES=%d\r\n", failures);
    _lwrite(f, testLog, testBytes);
    _lwrite(f, line, strlen(line));
    _lclose(f);
    ExitWindows(0L, 0);
}

static void stick(int x, int y, unsigned buttons, int times)
{
    unsigned i, b, tx = 50 + x * 2, ty = 50 + y * 2;

    while (times--) {
        for (i = 0; i < JOY_SAMPLES; i++) {
            b = (~(buttons << (port * 2)) & 15) << 4;
            if (i < tx)
                b |= 5;
            if (i < ty)
                b |= 10;
            raw[i] = (BYTE)b;
        }
        simTime += 55UL;
        process(simTime);
    }
}

/* the two steps as a person does them */
static void ready(void)
{
    choose(IDM_SETUP);
    stick(50, 50, 0, 1);
    check("the middle alone is not enough", collecting && !wide());
    stick(0, 0, 0, 1);
    stick(100, 100, 0, 1);
    stick(50, 50, 0, 1);
    check("the edge was found", collecting && wide());
    stick(50, 50, 1, 1);
}

static void testTick(void)
{
    static int busy;
    unsigned i;

    if (busy || GetTickCount() - testAt < 400UL)
        return;
    busy = 1;
    switch (testStage++) {
    case 0:
        check("starts silent", silent());
        choose(IDM_START);
        check("no start without a set-up", silent());
        ready();
        check("the stick's button ends the set-up and starts", !collecting && opened && state.armed && debug(1) == 1);
        stick(50, 50, 1, 4);
        check("a button still held stays silent", debug(0) == 0);
        break;
    case 1:
        stick(50, 50, 0, 1);
        stick(50, 50, 1, 2);
        check("the button plays F#4", debug(4) == 66 && debug(0) == 1);
        stick(49, 50, 1, 1);
        stick(51, 50, 1, 1);
        stick(50, 50, 1, 6);
        check("a trembling hand changes nothing", debug(4) == 66 && debug(0) == 1);
        stick(100, 0, 1, 4);
        check("right is C5, up is loud", debug(4) == 72 && debug(12) == 0);
        stick(0, 100, 1, 4);
        check("left is C4, down is quiet", debug(4) == 60 && debug(12) == 13);
        stick(0, 0, 0, 1);
        check("letting go is immediate", debug(0) == 0);
        stick(50, 50, 0, 4);
        stick(50, 50, 1, 2);
        check("pressing again sounds", debug(4) == 66);
        SendMessage(win, WM_KEYDOWN, VK_ESCAPE, 0L);
        check("Esc", silent());
        break;
    case 2:
        choose(IDM_START);
        stick(50, 50, 0, 1);
        stick(50, 50, 1, 2);
        check("start again", debug(0) == 1);
        for (i = 0; i < JOY_SAMPLES; i++)
            raw[i] = 0xff;
        simTime += 55UL;
        process(simTime);
        check("a pulled plug is silence", silent());
        stick(50, 50, 1, 4);
        check("and waits for Start", silent());
        stick(50, 50, 0, 1);
        choose(IDM_START);
        stick(50, 50, 0, 1);
        stick(50, 50, 1, 2);
        SendMessage(win, WM_ACTIVATE, 0, 0L);
        check("leaving the window releases everything", silent());
        SendMessage(win, WM_ACTIVATE, 1, 0L);
        check("coming back does not play", silent());
        choose(IDM_START);
        stick(50, 50, 0, 1);
        stick(50, 50, 1, 2);
        stick(50, 50, 3, 1);
        check("the second button mutes", silent());
        break;
    case 3:
        check("another program has the sound", OpenSound() >= 0);
        stick(50, 50, 0, 1);
        choose(IDM_START);
        check("then JoyMIDI waits", !opened && !state.armed);
        CloseSound();
        choose(IDM_START);
        stick(50, 50, 0, 1);
        fault = 1;
        stick(50, 50, 1, 2);
        check("a failing driver is silence", silent());
        choose(IDM_PORT);
        ready();
        stick(50, 50, 0, 1);
        stick(50, 50, 1, 2);
        check("the left stick plays", port == 1 && debug(0) == 1 && state.sounding == 66);
        mute(NULL);
        break;
    case 4:
        choose(IDM_SPEAKER);
        check("speaker on", pitOn && pit.proc);
        stick(50, 50, 0, 1);
        choose(IDM_START);
        stick(50, 50, 0, 1);
        stick(50, 50, 1, 2);
        check("the speaker plays an octave lower", debug(4) == 66 && pit.note == 54);
        stick(50, 50, 0, 1);
        check("and stops with the note", !pit.note && debug(0) == 0);
        choose(IDM_SPEAKER);
        check("speaker off", silent() && !pitOn);
        choose(IDM_SCALE + 1);
        stick(50, 50, 0, 1);
        choose(IDM_START);
        stick(50, 50, 0, 1);
        stick(50, 50, 1, 2);
        check("the major scale plays F for F#", debug(4) == 65);
        stick(43, 50, 1, 6);
        check("and holds it across the same note", debug(4) == 65 && debug(0) == 1);
        stick(50, 50, 0, 1);
        check("and lets it go", debug(0) == 0);
        choose(IDM_SCALE);
        break;
    case 5:
        SendMessage(win, WM_KEYDOWN, VK_LEFT, 0L);
        SendMessage(win, WM_KEYDOWN, VK_SPACE, 0L);
        check("Space plays the pad", hand && debug(0) == 1 && debug(4) == 65);
        SendMessage(win, WM_KEYUP, VK_SPACE, 0L);
        check("and stops", silent() && !hand);
        SendMessage(win, WM_LBUTTONDOWN, MK_LBUTTON, MAKELONG(px + 1, py + 1));
        check("the mouse plays the pad", hand && debug(4) == 60 && debug(12) == 0 && GetCapture() == win);
        SendMessage(win, WM_LBUTTONUP, 0, MAKELONG(px + 1, py + 1));
        check("and lets go", silent() && !hand && GetCapture() != win);
        SendMessage(win, WM_COMMAND, IDM_SOUND, 0L);
        handDown();
        check("the chosen sound reached the driver", debug(32) == 16);
        PostMessage(win, WM_CLOSE, 0, 0L);
        break;
    }
    testAt = GetTickCount();
    busy = 0;
}
