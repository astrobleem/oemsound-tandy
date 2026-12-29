/* PANEL: controls that draw fast on an 8088. SPDX-License-Identifier: MIT. See PANEL.H. */
#define WINVER 0x0300
#include <windows.h>
#include <string.h>
#include "PANEL.H"
#include "MINIFONT.H"

#define SHEET_W 512
#define SHEET_H 112
#define TILES   60

int pnW, pnH, pnX, pnColors;
COLORREF pnRGB[K_COLORS];
HBRUSH pnBrush[K_COLORS];

typedef struct { char text[PN_TEXT]; int w, h, x, y; BYTE style; } TILE;

static HWND win;
static PNCTL *ctl;
static int ctls, ctlRoom, down = -1, inside;
static PNCTL *found, *drawn;                    /* where the last search and the last drawing ended */
static HDC sheet;
static HBITMAP sheetMap, oldMap;
static TILE tile[TILES];
static int tiles, shelfX, shelfY, shelfH;

/* 16 colors; 640x200 has black, red, green and white; 320x200 has black, cyan, magenta and white */
static COLORREF rich[K_COLORS] = {
    RGB(0,0,0), RGB(64,64,64), RGB(192,192,192), RGB(255,255,255), RGB(0,255,0), RGB(255,255,0), RGB(255,0,0),
    RGB(0,255,255), RGB(0,255,0), RGB(255,255,0), RGB(255,0,0), RGB(255,0,255)
};
static COLORREF four640[K_COLORS] = {
    RGB(0,0,0), RGB(0,0,0), RGB(255,255,255), RGB(255,255,255), RGB(0,255,0), RGB(255,0,0), RGB(255,0,0),
    RGB(0,255,0), RGB(255,0,0), RGB(0,255,0), RGB(255,0,0), RGB(255,255,255)
};
static COLORREF four320[K_COLORS] = {
    RGB(0,0,0), RGB(0,0,0), RGB(255,255,255), RGB(255,255,255), RGB(0,255,255), RGB(255,0,255), RGB(255,0,255),
    RGB(0,255,255), RGB(255,0,255), RGB(0,255,255), RGB(255,0,255), RGB(255,255,255)
};

int PnStart(HWND w, PNCTL *list, int room)
{
    HDC dc = GetDC(w);
    COLORREF c;
    int i;

    win = w;
    ctl = found = drawn = list;
    ctlRoom = room;
    ctls = tiles = shelfX = shelfY = shelfH = 0;
    pnW = GetSystemMetrics(SM_CXSCREEN);
    pnH = GetSystemMetrics(SM_CYSCREEN);
    pnX = pnW >= 640 ? 2 : pnW >= 320;
    /* The four-color drivers keep four bits for a pixel, so ask what a color becomes. */
    c = GetNearestColor(dc, RGB(255,255,0));
    pnColors = GetRValue(c) > 100 && GetGValue(c) > 100 && GetBValue(c) < 100 ? 16 : 2;
    c = GetNearestColor(dc, pnW >= 640 ? RGB(0,255,0) : RGB(0,255,255));
    if (pnColors == 2 && GetRValue(c) < 100 && GetGValue(c) > 100)
        pnColors = 4;
    for (i = 0; i < K_COLORS; i++) {
        pnRGB[i] = pnColors >= 16 ? rich[i] : pnColors >= 4 ? (pnW >= 640 ? four640[i] : four320[i]) :
                   i == K_BACK || i == K_WELL ? RGB(0,0,0) : RGB(255,255,255);
        pnRGB[i] = GetNearestColor(dc, pnRGB[i]);               /* a solid color, never a dither */
        pnBrush[i] = CreateSolidBrush(pnRGB[i]);
    }
    sheet = CreateCompatibleDC(dc);
    sheetMap = CreateBitmap(SHEET_W, SHEET_H, 1, 1, NULL);
    ReleaseDC(w, dc);
    if (!sheet || !sheetMap)
        return 0;
    oldMap = SelectObject(sheet, sheetMap);
    return oldMap != NULL;
}

void PnStop(void)
{
    int i;
    if (sheet) {
        if (oldMap)
            SelectObject(sheet, oldMap);
        DeleteDC(sheet);
    }
    if (sheetMap)
        DeleteObject(sheetMap);
    for (i = 0; i < K_COLORS; i++)
        if (pnBrush[i])
            DeleteObject(pnBrush[i]);
    sheet = NULL;
    sheetMap = oldMap = NULL;
    win = NULL;
}

/* ---- tiles ---------------------------------------------------------------- */

/* rows of up to 16 pixels, each pixel `scale` wide, written as ink (0) on paper (1) */
static void stamp(int x, int y, WORD *row, int wide, int high, int scale)
{
    static BYTE bits[28];
    HBITMAP map, was;
    HDC dc;
    int i, k, bytes = wide * scale > 16 ? 4 : 2;

    memset(bits, 0xff, sizeof bits);
    for (i = 0; i < high; i++)
        for (k = 0; k < wide * scale; k++)
            if (row[i] & (0x8000 >> (k / scale)))
                bits[i * bytes + (k >> 3)] &= ~(0x80 >> (k & 7));
    map = CreateBitmap(wide * scale, high, 1, 1, (LPSTR)bits);
    dc = CreateCompatibleDC(sheet);
    if (map && dc) {
        was = SelectObject(dc, map);
        BitBlt(sheet, x, y, wide * scale, high, dc, 0, 0, SRCAND);
        SelectObject(dc, was);
    }
    if (dc)
        DeleteDC(dc);
    if (map)
        DeleteObject(map);
}

static int miniIndex(char c)
{
    if (c >= 'a' && c <= 'z')
        c -= 32;
    return c > 32 && c < 96 ? c - 33 : -1;
}

static int miniLength(char *s)
{
    int n = 0, i;
    for (; *s; s++) {
        i = miniIndex(*s);
        n += (i < 0 ? 2 : miniWide[i]) + 1;
    }
    return n ? n - 1 : 0;
}

/* the whole word as one bitmap, so that a small label costs one blit */
static void miniText(HDC to, int x, int y, int room, char *s, DWORD how)
{
    static BYTE bits[5][24];
    HBITMAP map, was;
    HDC dc;
    int wide = miniLength(s), i, k, r, at = 0;

    if (wide > 190 || !wide)
        return;
    memset(bits, 0xff, sizeof bits);
    k = ((wide + 15) >> 4) * 2;                 /* bytes in a row; rows follow each other */
    for (; *s; s++) {
        i = miniIndex(*s);
        if (i >= 0)
            for (r = 0; r < 5; r++) {
                WORD v = miniRow[i][r];
                int c;
                for (c = 0; c < (int)miniWide[i]; c++, v <<= 1)
                    if (v & 0x8000)
                        ((BYTE *)bits)[r * k + ((at + c) >> 3)] &= ~(0x80 >> ((at + c) & 7));
            }
        at += (i < 0 ? 2 : miniWide[i]) + 1;
    }
    map = CreateBitmap(wide, 5, 1, 1, (LPSTR)bits);
    dc = CreateCompatibleDC(sheet);
    if (map && dc) {
        was = SelectObject(dc, map);
        BitBlt(to, x, y, wide < room ? wide : room, 5, dc, 0, 0, how);
        SelectObject(dc, was);
    }
    if (dc)
        DeleteDC(dc);
    if (map)
        DeleteObject(map);
}

static void block(int x, int y, int w, int h, DWORD how)
{
    PatBlt(sheet, x, y, w, h, how);
}

/* bits: top, middle, bottom, upper left, upper right, lower left, lower right */
static void segments(int x, int y, int w, int h, char c)
{
    static BYTE on[10] = {0x7d, 0x50, 0x37, 0x57, 0x5a, 0x4f, 0x6f, 0x51, 0x7f, 0x5f};
    int t = pnX > 1 ? 4 : 2, m = (h - 2) / 2, v = h / 2;
    BYTE b;

    if (c == ':') {
        block(x + (w - t) / 2, y + h / 4, t, 2, BLACKNESS);
        block(x + (w - t) / 2, y + h - h / 4 - 2, t, 2, BLACKNESS);
        return;
    }
    if (c < '0' || c > '9')
        return;
    b = on[c - '0'];
    if (b & 1)  block(x + 1, y, w - 2, 2, BLACKNESS);
    if (b & 2)  block(x + 1, y + m, w - 2, 2, BLACKNESS);
    if (b & 4)  block(x + 1, y + h - 2, w - 2, 2, BLACKNESS);
    if (b & 8)  block(x, y + 1, t, v - 1, BLACKNESS);
    if (b & 16) block(x + w - t, y + 1, t, v - 1, BLACKNESS);
    if (b & 32) block(x, y + v, t, h - v - 1, BLACKNESS);
    if (b & 64) block(x + w - t, y + v, t, h - v - 1, BLACKNESS);
}

static void drawTile(TILE *t)
{
    int x = t->x, y = t->y, w = t->w, h = t->h, kind = t->style & 15, cut = pnX > 1 ? 2 : 1;
    int icon = 0, iw = 0, room, tw, th = 0, tx, mini;
    char *s = t->text;
    HFONT old;
    TEXTMETRIC tm;
    DWORD e;

    block(x, y, w, h, WHITENESS);
    if (kind == S_PAD) {                        /* corners */
        block(x, y, cut, 1, BLACKNESS);
        block(x + w - cut, y, cut, 1, BLACKNESS);
        block(x, y + h - 1, cut, 1, BLACKNESS);
        block(x + w - cut, y + h - 1, cut, 1, BLACKNESS);
    }
    if (kind == S_KEY) {                        /* outline; the corners stay open */
        block(x + cut, y, w - 2 * cut, 1, BLACKNESS);
        block(x + cut, y + h - 1, w - 2 * cut, 1, BLACKNESS);
        block(x, y + 1, cut, h - 2, BLACKNESS);
        block(x + w - cut, y + 1, cut, h - 2, BLACKNESS);
    }
    if (kind == S_DOT) {
        block(x + w / 2 - (cut > 1), y + h / 2 - 1, cut * 2, 2, BLACKNESS);
        return;
    }
    if (kind == S_SEG) {
        segments(x, y, w, h, *s);
        return;
    }
    if (kind == S_BAR || !*s)
        return;
    if (*s > 0 && *s <= MINI_PICS) {
        icon = *s++;
        iw = picWide[icon - 1] * (pnX > 1 ? 2 : 1);
        if (pnW < 320 && !*s && w < 14)
            iw = picWide[icon - 1];
    }
    room = w - (kind == S_KEY ? 2 * cut + 2 : 2) - (icon && *s ? iw + 2 * cut : icon ? iw : 0);
    old = SelectObject(sheet, GetStockObject(t->style & S_FIXED ? SYSTEM_FIXED_FONT : SYSTEM_FONT));
    mini = (t->style & S_MINI) != 0;
    tw = 0;
    if (*s) {
        e = GetTextExtent(sheet, s, strlen(s));
        GetTextMetrics(sheet, &tm);
        tw = LOWORD(e);
        th = tm.tmAscent - tm.tmInternalLeading;        /* the capitals */
        if (tw > room || th + 2 > h)
            mini = 1;
        if (mini) {
            tw = miniLength(s);
            th = 5;
        }
    }
    tx = kind == S_LEFT ? x + 2 * cut : x + (w - tw - (icon ? iw + (*s ? 2 * cut : 0) : 0)) / 2;
    if (icon) {
        stamp(tx, y + (h - 7) / 2, picRow[icon - 1], picWide[icon - 1], 7, iw / picWide[icon - 1]);
        tx += iw + 2 * cut;
    }
    if (*s && mini)
        miniText(sheet, tx, y + (h - 5) / 2, x + w - tx, s, SRCAND);
    else if (*s) {
        SetBkMode(sheet, TRANSPARENT);
        TextOut(sheet, tx, y + (h - th) / 2 - tm.tmInternalLeading, s, strlen(s));
    }
    SelectObject(sheet, old);
}

static TILE *findTile(int w, int h, int style, char *text)
{
    TILE *t;
    int i;

    for (i = 0, t = tile; i < tiles; i++, t++)
        if (t->w == w && t->h == h && t->style == (BYTE)style && !strcmp(t->text, text))
            return t;
    for (;;) {                                  /* a new one: put it on a shelf of the sheet */
        if (shelfX + w > SHEET_W) {
            shelfX = 0;
            shelfY += shelfH;
            shelfH = 0;
        }
        if (tiles < TILES && shelfY + (h > shelfH ? h : shelfH) <= SHEET_H)
            break;
        tiles = shelfX = shelfY = shelfH = 0;   /* full: start again */
    }
    t = &tile[tiles++];
    strcpy(t->text, text);
    t->w = w;
    t->h = h;
    t->style = (BYTE)style;
    t->x = shelfX;
    t->y = shelfY;
    shelfX += (w + 15) & ~15;                   /* whole words copy faster */
    if (h > shelfH)
        shelfH = h;
    drawTile(t);
    return t;
}

void PnTile(HDC dc, int x, int y, int w, int h, int style, int ink, int paper, char *text)
{
    TILE *t = findTile(w, h, style, text);
    SetTextColor(dc, pnRGB[ink]);
    SetBkColor(dc, pnRGB[paper]);
    BitBlt(dc, x, y, w, h, sheet, t->x, t->y, SRCCOPY);
}

/* one line of any length: Windows' letters when they fit, else the small ones */
void PnLine(HDC dc, int x, int y, int w, int h, int ink, int paper, char *text)
{
    RECT r;
    TEXTMETRIC tm;
    HFONT old = SelectObject(dc, GetStockObject(SYSTEM_FONT));

    SetRect(&r, x, y, x + w, y + h);
    SetTextColor(dc, pnRGB[ink]);
    SetBkColor(dc, pnRGB[paper]);
    if ((int)LOWORD(GetTextExtent(dc, text, strlen(text))) <= w) {
        GetTextMetrics(dc, &tm);
        ExtTextOut(dc, x, y + (h - tm.tmHeight) / 2, ETO_OPAQUE | ETO_CLIPPED, &r, text, strlen(text), NULL);
    } else {
        ExtTextOut(dc, x, y, ETO_OPAQUE, &r, "", 0, NULL);
        miniText(dc, x, y + (h - 5) / 2, w, text, SRCCOPY);
    }
    SelectObject(dc, old);
}

void PnFill(HDC dc, int x, int y, int w, int h, int color)
{
    HBRUSH old = SelectObject(dc, pnBrush[color]);
    PatBlt(dc, x, y, w, h, PATCOPY);
    SelectObject(dc, old);
}

void PnFrame(HDC dc, int x, int y, int w, int h, int color)
{
    HBRUSH old = SelectObject(dc, pnBrush[color]);
    int v = pnX > 1 ? 2 : 1;
    PatBlt(dc, x, y, w, 1, PATCOPY);
    PatBlt(dc, x, y + h - 1, w, 1, PATCOPY);
    PatBlt(dc, x, y + 1, v, h - 2, PATCOPY);
    PatBlt(dc, x + w - v, y + 1, v, h - 2, PATCOPY);
    SelectObject(dc, old);
}

/* ---- controls ------------------------------------------------------------- */

int PnAdd(int id, int x, int y, int w, int h, int style, int ink, int paper, char *text, int flags)
{
    PNCTL *c;
    if (ctls >= ctlRoom)
        return 0;
    c = &ctl[ctls++];
    c->id = id;
    c->x = x;
    c->y = y;
    c->w = w;
    c->h = h;
    c->style = (BYTE)style;
    c->ink = (BYTE)ink;
    c->paper = (BYTE)paper;
    c->flags = (BYTE)flags;
    c->dirty = 1;
    strncpy(c->text, text, PN_TEXT - 1);
    c->text[PN_TEXT - 1] = 0;
    return 1;
}

/* Programs ask in the order in which they added the controls, so the search goes on where the last
 * one ended. Pointers, because an index into the table is a multiplication: 25 microseconds. */
PNCTL *PnGet(int id)
{
    int i;
    PNCTL *c = found, *end = ctl + ctls;

    for (i = ctls; i > 0; i--) {
        if (c->id == id)
            return found = c;
        if (++c == end)
            c = ctl;
    }
    return NULL;
}

void PnSet(int id, char *text, int style, int ink, int paper)
{
    PNCTL *c = PnGet(id);
    if (!c)
        return;
    if (text && strncmp(c->text, text, PN_TEXT - 1)) {
        strncpy(c->text, text, PN_TEXT - 1);
        c->dirty = 1;
    }
    if (style >= 0 && c->style != (BYTE)style) {
        c->style = (BYTE)style;
        c->dirty = 1;
    }
    if (ink >= 0 && c->ink != (BYTE)ink) {
        c->ink = (BYTE)ink;
        c->dirty = 1;
    }
    if (paper >= 0 && c->paper != (BYTE)paper) {
        c->paper = (BYTE)paper;
        c->dirty = 1;
    }
}

void PnFlag(int id, int flag, int on)
{
    PNCTL *c = PnGet(id);
    if (c && !!on != !!(c->flags & flag)) {
        c->flags ^= (BYTE)flag;
        c->dirty = 1;
    }
}

void PnMark(RECT *a)
{
    int i;
    PNCTL *c;
    for (i = 0, c = ctl; i < ctls; i++, c++)
        if (!a || (c->x < a->right && c->x + c->w > a->left && c->y < a->bottom && c->y + c->h > a->top))
            c->dirty = 1;
}

int PnWaiting(void)
{
    PNCTL *c = ctl, *end = ctl + ctls;
    for (; c < end; c++)
        if (c->dirty)
            return 1;
    return 0;
}

static void show(PNCTL *c, int pressed)
{
    HDC dc = GetDC(win);
    int ink = c->ink, paper = c->paper, v;

    c->dirty = 0;
    if ((c->flags & F_HIDDEN) || (c->style & 15) == S_BAR)
        PnFill(dc, c->x, c->y, c->w, c->h, c->flags & F_HIDDEN ? K_BACK : c->paper);
    else {
        if (c->flags & F_OFF) {
            ink = pnColors >= 16 ? K_WELL : K_SOFT;
            paper = K_BACK;
        }
        if (pressed) {
            v = ink;
            ink = paper;
            paper = v;
        }
        PnTile(dc, c->x, c->y, c->w, c->h, c->style, ink, paper, c->text);
    }
    ReleaseDC(win, dc);
}

void PnNow(int id)
{
    PNCTL *c = PnGet(id);
    if (win && c && c->dirty)
        show(c, 0);
}

int PnDraw(void)
{
    int i;
    PNCTL *c, *end = ctl + ctls;

    if (!win)
        return 0;
    for (i = ctls; i > 0; i--) {                /* go round, so that nothing waits forever */
        c = drawn;
        if (++drawn == end)
            drawn = ctl;
        if (c->dirty) {
            show(c, down >= 0 && inside && c == ctl + down);
            return 1;
        }
    }
    return 0;
}

int PnHit(int x, int y)
{
    int i;
    PNCTL *c;
    for (i = 0, c = ctl; i < ctls; i++, c++)
        if (!(c->flags & (F_HIDDEN | F_OFF)) && x >= c->x && x < c->x + c->w && y >= c->y && y < c->y + c->h)
            return c->id;
    return 0;
}

/* A button goes down at once and works when it is let go inside, like any Windows button. */
int PnMouse(unsigned m, LONG at)
{
    int x = (int)LOWORD(at), y = (int)HIWORD(at), i, now;

    if (m == WM_LBUTTONDOWN || m == WM_LBUTTONDBLCLK) {
        for (i = 0; i < ctls; i++)
            if ((ctl[i].flags & (F_BUTTON | F_HIDDEN | F_OFF)) == F_BUTTON && x >= ctl[i].x &&
                x < ctl[i].x + ctl[i].w && y >= ctl[i].y && y < ctl[i].y + ctl[i].h) {
                down = i;
                inside = 1;
                SetCapture(win);
                show(&ctl[i], 1);
                return 1;
            }
        return 0;
    }
    if (down < 0)
        return 0;
    i = down;
    now = x >= ctl[i].x && x < ctl[i].x + ctl[i].w && y >= ctl[i].y && y < ctl[i].y + ctl[i].h;
    if (m == WM_MOUSEMOVE && now != inside) {
        inside = now;
        show(&ctl[i], inside);
    }
    if (m == WM_LBUTTONUP) {
        down = -1;
        ReleaseCapture();
        if (inside)
            show(&ctl[i], 0);
        if (now)
            SendMessage(win, WM_COMMAND, ctl[i].id, 0L);
    }
    return 1;
}
