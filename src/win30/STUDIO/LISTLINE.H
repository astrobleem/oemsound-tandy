/* LISTLINE.H: reads an M3U song list letter by letter. SPDX-License-Identifier: MIT.
 * Plain C: HOSTTEST.C checks it on any computer. */
#define LIST_LINE 144
#define LIST_END  (-1)          /* pass this once after the last letter; letters are 0 to 255 */

static char listText[LIST_LINE];
static int listUsed;            /* LIST_LINE: this line is too long for a path, skip it */

/* 1 when c ends a line that names a file: listText is its path then. A name without a folder means
 * the folder `home`, which ends in a backslash. */
static int listByte(int c, char *home)
{
    int n = listUsed, h = strlen(home);

    if (c != '\r' && c != '\n' && c != LIST_END) {
        if (n < LIST_LINE)
            listText[listUsed++] = (char)c;
        return 0;
    }
    listUsed = 0;
    if (!n || n == LIST_LINE || listText[0] == '#')
        return 0;
    listText[n] = 0;
    if (!strchr(listText, '\\') && listText[1] != ':') {
        if (n + h >= LIST_LINE)
            return 0;
        memmove(listText + h, listText, n + 1);
        memcpy(listText, home, h);
    }
    return 1;
}
