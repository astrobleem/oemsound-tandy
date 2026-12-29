/* PANEL: controls that draw fast on an 8088. SPDX-License-Identifier: MIT
 *
 * Every button, pad and label is a one-color picture made once in memory. Showing it is then a
 * single BitBlt in any two colors, about a quarter of the time that a fill and a TextOut take. The
 * controls are not child windows: the program draws them one at a time between its other work.
 *
 * All of this belongs to one main window. Include windows.h first.
 */
#ifndef PANEL_H
#define PANEL_H

/* colors, by purpose; PnStart picks what the display can show */
enum { K_BACK, K_WELL, K_SOFT, K_TEXT, K_LIT, K_WARN, K_HOT, K_L1, K_L2, K_L3, K_L4, K_L5, K_COLORS };

/* tile styles */
#define S_LABEL  0              /* text in the middle */
#define S_LEFT   1              /* text at the left */
#define S_PAD    2              /* filled, round corners */
#define S_KEY    3              /* outline, round corners */
#define S_DOT    4              /* empty pad: a small dot */
#define S_BAR    5              /* no text: a plain bar */
#define S_SEG    6              /* one digit, or :, as a display shows it */
#define S_FIXED  16             /* add: letters of one width */
#define S_MINI   32             /* add: always the small letters */

/* control flags */
#define F_BUTTON 1              /* sends WM_COMMAND when clicked */
#define F_OFF    2              /* shown soft, does not answer */
#define F_HIDDEN 4
#define F_CELL   8              /* the program handles the mouse itself */

#define PN_TEXT  20
typedef struct {
    int id, x, y, w, h;
    BYTE style, ink, paper, flags, dirty;
    char text[PN_TEXT];
} PNCTL;

extern int pnW, pnH, pnX, pnColors;     /* the screen; pnX is 1 for 320 pixels, 2 for 640, 0 for 160 */
extern COLORREF pnRGB[K_COLORS];
extern HBRUSH pnBrush[K_COLORS];

int  PnStart(HWND w, PNCTL *list, int room);    /* in WM_CREATE; 0: out of memory */
void PnStop(void);                              /* in WM_DESTROY */
int  PnAdd(int id, int x, int y, int w, int h, int style, int ink, int paper, char *text, int flags);
PNCTL *PnGet(int id);
void PnSet(int id, char *text, int style, int ink, int paper);  /* text NULL or number -1: keep */
void PnFlag(int id, int flag, int on);
void PnMark(RECT *area);                        /* in WM_PAINT; NULL: everything */
int  PnDraw(void);                              /* draw one waiting control; 0: none was waiting */
void PnNow(int id);                             /* draw this one first */
int  PnWaiting(void);
int  PnHit(int x, int y);                       /* id, or 0 */
int  PnMouse(unsigned message, LONG position);  /* buttons; 1: handled */
void PnTile(HDC dc, int x, int y, int w, int h, int style, int ink, int paper, char *text);
void PnLine(HDC dc, int x, int y, int w, int h, int ink, int paper, char *text);
void PnFill(HDC dc, int x, int y, int w, int h, int color);
void PnFrame(HDC dc, int x, int y, int w, int h, int color);
void PnIcon(HDC dc, int x, int y, WORD *icon);  /* the minimized program */
#endif
