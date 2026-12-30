/* WRAP.H: how wide the small letters are, and where a line of them breaks. SPDX-License-Identifier: MIT.
 * Plain C: HOSTTEST.C checks it on any computer. Needs MINIFONT.H. */
#define WRAP_TEXT 64            /* no status line is longer; a letter is at most 6 pixels wide */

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

/* Put s into one or two rows of w pixels, broken between words. What does not fit even then ends in
 * three dots, so that nothing disappears without a sign. Returns the number of rows. */
static int miniWrap(char *s, int w, int rows, char out[2][WRAP_TEXT])
{
    int r, n, cut;

    for (r = 0; r < rows; r++) {
        while (r && *s == ' ')
            s++;
        strncpy(out[r], s, WRAP_TEXT - 1);
        out[r][WRAP_TEXT - 1] = 0;
        if (miniLength(out[r]) <= w)
            return r + 1;
        n = strlen(out[r]);
        if (r + 1 == rows) {                    /* the last one */
            do
                strcpy(out[r] + --n, "...");
            while (n && miniLength(out[r]) > w);
            return rows;
        }
        while (n && miniLength(out[r]) > w)
            out[r][--n] = 0;
        for (cut = n; cut && s[cut] != ' '; cut--)
            ;
        if (cut)
            out[r][n = cut] = 0;
        s += n;
    }
    return rows;
}
