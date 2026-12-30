/* FILEBOX.H: open and save, for every Tandy screen. SPDX-License-Identifier: MIT
 *
 * fileBox(inst, owner, "Open pattern", "BTS", path, 0) lists *.BTS, folders and drives. It returns 1
 * with the complete name in path (144 characters). With saving = 1 a name can be typed; the
 * extension is added. DOS's current folder is the same afterwards. The .DEF file exports FileProc.
 * For opening, ext can be a list like "MID;VGM". Set fbAll to the text of a third button, such as
 * "Add &all"; then 2 is also possible, with only the folder in path.
 */
#include <direct.h>
#include <dos.h>
#define FB_LIST 901
#define FB_NAME 902
#define FB_PATH 903
static char fbExt[28], fbPath[144], fbName[16], *fbAll;
static int fbSaving;

static int fbList(HWND w, char *spec)
{
    char cwd[144], show[24];
    int n, room = GetSystemMetrics(SM_CXSCREEN) >= 320 ? 22 : 15;

    char *e = strchr(fbExt, ';'), more[8];

    if (!DlgDirList(w, spec, FB_LIST, 0, 0x4010 | 0x0021))      /* files, folders and drives */
        return 0;
    for (; e; e = strchr(e + 1, ';')) {
        strcpy(more, "*.");
        strncat(more, e + 1, 3);
        SendDlgItemMessage(w, FB_LIST, LB_DIR, 0x0021, (LONG)(LPSTR)more);
    }
    if (getcwd(cwd, sizeof cwd)) {
        n = strlen(cwd);
        if (n > room) {
            strcpy(show, "...");
            strcat(show, cwd + n - room + 3);
        } else
            strcpy(show, cwd);
        SetDlgItemText(w, FB_PATH, show);
    }
    return 1;
}

static void fbLayout(HWND w)
{
    HANDLE inst = GetWindowWord(w, GWW_HINSTANCE);
    int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    int m = sw >= 640 ? 16 : sw >= 320 ? 8 : 4, inner = sw >= 640 ? 288 : sw >= 320 ? 176 : 136;
    int line, y = 4, ww, hh, bw, rows = fbSaving || fbAll ? 5 : 7;
    RECT r, c;
    HDC dc = GetDC(w);
    TEXTMETRIC tm;
    HWND b;

    GetTextMetrics(dc, &tm);
    ReleaseDC(w, dc);
    line = tm.tmHeight;
    GetWindowRect(w, &r);
    GetClientRect(w, &c);
    CreateWindow("static", "", WS_CHILD | WS_VISIBLE | SS_LEFT | SS_NOPREFIX, m, y, inner, line, w, (HMENU)FB_PATH, inst, NULL);
    y += line + 2;
    if (fbSaving) {
        CreateWindow("edit", fbName, WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | ES_AUTOHSCROLL, m, y, inner, line + 5, w, (HMENU)FB_NAME, inst, NULL);
        SendDlgItemMessage(w, FB_NAME, EM_LIMITTEXT, 12, 0L);
        y += line + 8;
    }
    CreateWindow("listbox", "", WS_CHILD | WS_VISIBLE | WS_BORDER | WS_TABSTOP | WS_VSCROLL | LBS_NOTIFY | LBS_SORT, m, y, inner, line * rows + 2, w, (HMENU)FB_LIST, inst, NULL);
    y += line * rows + 6;
    bw = (inner - m) / 2;
    b = CreateWindow("button", fbSaving ? "&Save" : "&Open", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, m, y, bw, line + 7, w, (HMENU)IDOK, inst, NULL);
    CreateWindow("button", "Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP, m + bw + m, y, bw, line + 7, w, (HMENU)IDCANCEL, inst, NULL);
    y += line + 11;
    if (fbAll && !fbSaving) {
        CreateWindow("button", fbAll, WS_CHILD | WS_VISIBLE | WS_TABSTOP, m, y, inner, line + 7, w, (HMENU)IDYES, inst, NULL);
        y += line + 11;
    }
    ww = inner + 2 * m + r.right - r.left - c.right;
    hh = y + r.bottom - r.top - c.bottom;
    MoveWindow(w, ww < sw ? (sw - ww) / 2 : 0, hh < sh ? (sh - hh) / 2 : 0, ww, hh, FALSE);
    (void)b;
    SendMessage(w, DM_SETDEFID, IDOK, 0L);
}

/* 8.3, no wildcards, and our extension or none (then it is added) */
static int fbGood(char *s)
{
    char *dot = strchr(s, '.');
    char *e = fbExt;
    int n;

    AnsiUpper(s);
    n = dot ? dot - s : strlen(s);
    if (n < 1 || n > 8 || strcspn(s, " *?:\\/<>|+=;,[]\"") != strlen(s))
        return 0;
    if (dot) {                                  /* one of the list */
        for (; e; e = strchr(e, ';') ? strchr(e, ';') + 1 : NULL) {
            n = strcspn(e, ";");
            if ((int)strlen(dot + 1) == n && !strncmp(dot + 1, e, n))
                return 1;
        }
        return 0;
    } else {
        strcat(s, ".");
        strcat(s, fbExt);
    }
    return 1;
}

BOOL FAR PASCAL FileProc(HWND w, unsigned m, WORD a, LONG b)
{
    char item[144], cwd[144];
    int n;

    if (m == WM_INITDIALOG) {
        fbLayout(w);
        strcpy(item, fbPath);
        if (!fbList(w, item)) {
            strcpy(item, "*.");
            strncat(item, fbExt, 3);
            fbList(w, item);
        }
        SendDlgItemMessage(w, FB_LIST, LB_SETCURSEL, 0, 0L);
        SetFocus(GetDlgItem(w, fbSaving ? FB_NAME : FB_LIST));
        if (fbSaving)
            SendDlgItemMessage(w, FB_NAME, EM_SETSEL, 0, MAKELONG(0, 32767));
        return FALSE;
    }
    if (m == WM_COMMAND && a == FB_LIST && HIWORD(b) == LBN_SELCHANGE && fbSaving &&
        SendDlgItemMessage(w, FB_LIST, LB_GETCURSEL, 0, 0L) != LB_ERR && !DlgDirSelect(w, item, FB_LIST)) {
        SetDlgItemText(w, FB_NAME, item);
        return TRUE;
    }
    if (m == WM_COMMAND && (a == IDOK || (a == FB_LIST && HIWORD(b) == LBN_DBLCLK))) {
        n = fbSaving && a == IDOK && GetFocus() != GetDlgItem(w, FB_LIST);
        if (!n && SendDlgItemMessage(w, FB_LIST, LB_GETCURSEL, 0, 0L) != LB_ERR) {
            if (DlgDirSelect(w, item, FB_LIST)) {               /* a folder or a drive: go there */
                strcat(item, "*.");
                strncat(item, fbExt, 3);
                if (!fbList(w, item))
                    MessageBeep(0);
                return TRUE;
            }
        } else if (fbSaving)
            GetDlgItemText(w, FB_NAME, item, 14);
        else
            return TRUE;
        if (!fbGood(item) || !getcwd(cwd, sizeof cwd) || strlen(cwd) + strlen(item) + 2 > sizeof fbPath) {
            MessageBeep(0);
            return TRUE;
        }
        strcpy(fbPath, cwd);
        n = strlen(cwd);
        if (n && cwd[n - 1] != '\\')
            strcat(fbPath, "\\");
        strcat(fbPath, item);
        EndDialog(w, 1);
        return TRUE;
    }
    if (m == WM_COMMAND && a == IDYES) {
        if (getcwd(fbPath, sizeof fbPath))
            EndDialog(w, 2);
        return TRUE;
    }
    if (m == WM_COMMAND && a == IDCANCEL) {
        EndDialog(w, 0);
        return TRUE;
    }
    return FALSE;
}

static int fileBox(HANDLE inst, HWND owner, char *title, char *ext, char *path, int saving)
{
    HANDLE mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 16L + lstrlen(title));
    unsigned char FAR *t = mem ? (unsigned char FAR *)GlobalLock(mem) : NULL;
    char cwd[144], *cut;
    unsigned drive, drives;
    int r = 0;
    FARPROC proc;

    if (!t) {
        if (mem)
            GlobalFree(mem);
        return 0;
    }
    strcpy(fbExt, ext);
    fbSaving = saving;
    fbName[0] = 0;
    strcpy(fbPath, path);
    cut = strrchr(fbPath, '\\');
    if (cut) {
        strncpy(fbName, cut + 1, 12);
        fbName[12] = 0;
        cut[1] = 0;
    } else
        fbPath[0] = 0;
    strcat(fbPath, "*.");
    strncat(fbPath, ext, 3);
    *(DWORD FAR *)t = WS_POPUP | WS_VISIBLE | WS_CAPTION | WS_SYSMENU | DS_MODALFRAME;
    *(int FAR *)(t + 9) = 40;
    *(int FAR *)(t + 11) = 40;
    lstrcpy((LPSTR)t + 15, title);
    GlobalUnlock(mem);
    getcwd(cwd, sizeof cwd);
    _dos_getdrive(&drive);
    proc = MakeProcInstance((FARPROC)FileProc, inst);
    if (proc) {
        r = DialogBoxIndirect(inst, mem, owner, proc);
        FreeProcInstance(proc);
    }
    GlobalFree(mem);
    _dos_setdrive(drive, &drives);
    chdir(cwd);
    if (r < 0)
        r = 0;
    if (r)
        strcpy(path, fbPath);
    return r;
}
