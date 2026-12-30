/* BOX.H: a message box that fits every Tandy screen.
 *
 * Windows 3.0 makes a message box wider than a 160 pixel screen, so No, Cancel and even OK can be
 * out of sight. This one measures its text and buttons. It is an ordinary modal dialog: Tab, Enter,
 * the letters Y and N and Escape work as usual, and Escape means Cancel or No.
 *
 * The program's .DEF file exports BoxProc. The same file serves the examples of oemdisplay-tandy.
 */
#define BOX_OK           0
#define BOX_YESNO        1
#define BOX_YESNOCANCEL  2

static char *boxText;
static int boxType;

static void boxLayout(HWND dlg)
{
    static char *name[4] = {"OK", "&Yes", "&No", "Cancel"};
    static int id[4] = {IDOK, IDYES, IDNO, IDCANCEL};
    int bw[4], all = 0;
    int first = boxType ? 1 : 0, count = boxType == BOX_OK ? 1 : boxType + 1;
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    int mx = sw >= 640 ? 20 : sw >= 320 ? 10 : 4, my = 6, gap = mx > 8 ? 8 : 4;
    int i, x, w, h, bh, inner, extraW, extraH;
    HANDLE inst = GetWindowWord(dlg, GWW_HINSTANCE);
    TEXTMETRIC tm;
    RECT rw, rc, rt;
    HWND b;
    HDC dc = GetDC(dlg);

    GetWindowRect(dlg, &rw);
    GetClientRect(dlg, &rc);
    extraW = rw.right - rw.left - rc.right;             /* the frame and the title bar */
    extraH = rw.bottom - rw.top - rc.bottom;
    GetTextMetrics(dc, &tm);
    SetRect(&rt, 0, 0, sw - extraW - 2 * mx, 0);
    if (rt.right > 300)
        rt.right = 300;
    DrawText(dc, boxText, -1, &rt, DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
    for (i = first; i < first + count; i++) {
        x = name[i][0] == '&';                          /* the & is not drawn */
        bw[i] = LOWORD(GetTextExtent(dc, name[i] + x, lstrlen(name[i]) - x)) + 2 * gap + 6;
        if (bw[i] < 36)
            bw[i] = 36;
        all += bw[i] + gap;
    }
    all -= gap;
    ReleaseDC(dlg, dc);
    bh = tm.tmHeight + 8;
    inner = all > rt.right ? all : rt.right;
    w = inner + 2 * mx + extraW;
    h = my + rt.bottom + my + bh + my + extraH;
    MoveWindow(dlg, w < sw ? (sw - w) / 2 : 0, h < sh ? (sh - h) / 2 : 0, w, h, FALSE);
    CreateWindow("static", boxText, WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX,
                 mx, my, inner, rt.bottom, dlg, (HMENU)-1, inst, NULL);
    x = mx + (inner - all) / 2;
    for (i = first; i < first + count; i++) {
        b = CreateWindow("button", name[i], WS_CHILD | WS_VISIBLE | WS_TABSTOP |
                         (i == first ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON),
                         x, my + rt.bottom + my, bw[i], bh, dlg, (HMENU)id[i], inst, NULL);
        if (i == first)
            SetFocus(b);
        x += bw[i] + gap;
    }
    SendMessage(dlg, DM_SETDEFID, id[first], 0L);
}

BOOL FAR PASCAL BoxProc(HWND dlg, unsigned m, WORD wp, LONG lp)
{
    if (m == WM_INITDIALOG) {
        boxLayout(dlg);
        return FALSE;                                   /* the first button has the focus */
    }
    if (m == WM_COMMAND && (wp == IDOK || wp == IDCANCEL || wp == IDYES || wp == IDNO)) {
        if (wp == IDCANCEL && boxType != BOX_YESNOCANCEL)
            wp = boxType == BOX_YESNO ? IDNO : IDOK;
        if (wp == IDOK && boxType != BOX_OK)            /* Enter, away from the buttons */
            wp = IDYES;
        EndDialog(dlg, wp);
        return TRUE;
    }
    (void)lp;
    return FALSE;
}

static int box(HANDLE inst, HWND owner, char *text, char *title, int type)
{
    static UINT plain[3] = {MB_OK, MB_YESNO, MB_YESNOCANCEL};
    HANDLE mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 16L + lstrlen(title));
    unsigned char FAR *t;
    FARPROC proc;
    int r = -1;

    boxText = text;
    boxType = type;
    t = mem ? (unsigned char FAR *)GlobalLock(mem) : NULL;
    if (t) {
        /* a dialog without controls: style, count, x, y, w, h, no menu, no class, the title */
        *(DWORD FAR *)t = WS_POPUP | WS_VISIBLE | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
        *(int FAR *)(t + 9) = 40;
        *(int FAR *)(t + 11) = 40;
        lstrcpy((LPSTR)t + 15, title);
        GlobalUnlock(mem);
        proc = MakeProcInstance((FARPROC)BoxProc, inst);
        if (proc) {
            r = DialogBoxIndirect(inst, mem, owner, proc);
            FreeProcInstance(proc);
        }
    }
    if (mem)
        GlobalFree(mem);
    return r == -1 ? MessageBox(owner, text, title, plain[type]) : r;
}
