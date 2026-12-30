/* HOSTTEST.C: the parts of the Studio that are plain C, checked on any computer.
 * SPDX-License-Identifier: MIT
 *   cc -x c -std=c89 -Wall -Werror -Wno-unused-variable -o hosttest src/win30/STUDIO/HOSTTEST.C && ./hosttest */
#include <stdio.h>
#include <string.h>
typedef unsigned char BYTE;
typedef unsigned short WORD;
#include "MINIFONT.H"
#include "WRAP.H"
#include "LISTLINE.H"

static int failures, checks;

static void check(char *what, int okay)
{
    checks++;
    failures += !okay;
    if (!okay)
        printf("FAIL %s\n", what);
}

/* what the list holds, one path per line */
static char *list(char *text)
{
    static char out[2000];

    out[0] = 0;
    for (;; text++) {
        if (listByte(*text ? (BYTE)*text : LIST_END, "C:\\STUDIO\\"))
            strcat(strcat(out, listText), "\n");
        if (!*text)
            return out;
    }
}

static void lists(void)
{
    char text[600], name[300];
    int n;

    check("names and full paths", !strcmp(list("A.MID\r\nD:\\B.MID\r\n\\C.MID\r\n"), "C:\\STUDIO\\A.MID\nD:\\B.MID\n\\C.MID\n"));
    check("no end of the last line", !strcmp(list("A.MID\r\nC:\\B.MID"), "C:\\STUDIO\\A.MID\nC:\\B.MID\n"));
    check("other ends of lines", !strcmp(list("A.MID\nB.MID\rC.MID\n\n"), "C:\\STUDIO\\A.MID\nC:\\STUDIO\\B.MID\nC:\\STUDIO\\C.MID\n"));
    check("comments", !*list("#EXTM3U\r\n#A.MID\r\n#C:\\B.MID"));
    check("every letter", !strcmp(list("A\377\201.MID"), "C:\\STUDIO\\A\377\201.MID\n"));
    check("nothing", !*list("") && !*list("\r\n\r\n"));
    /* The old code looked for a # where the folder of the kit ends, also in full paths. */
    check("a # inside a full path", !strcmp(list("C:\\STUDIO\\#1.MID\r\nC:\\MUSIC1\\#2.MID"), "C:\\STUDIO\\#1.MID\nC:\\MUSIC1\\#2.MID\n"));
    check("a short path after it", !strcmp(list("C:\\STUDIO\\#1.MID\r\nC:\\A.MID\r\n"), "C:\\STUDIO\\#1.MID\nC:\\A.MID\n"));
    for (n = 1; n < 300; n++) {                 /* whole or not at all, and the next line is safe */
        memset(name, 'X', n);
        name[n] = 0;
        strcat(strcpy(text, "C:\\"), name);
        strcat(text, "\r\nA.MID");
        list(text);
        check("a long full path", !strcmp(list(text), "C:\\STUDIO\\A.MID\n") == (n + 3 >= LIST_LINE));
        strcat(strcpy(text, name), "\r\nA.MID");
        check("a long name", !strcmp(list(text), "C:\\STUDIO\\A.MID\n") == (n + 10 >= LIST_LINE));
    }
}

static void hints(void)
{
    static char *longest = "The part starts with this sound; an @ in the text changes it";
    char out[2][WRAP_TEXT], text[WRAP_TEXT], back[2 * WRAP_TEXT];
    int n, w, rows, r, whole;

    check("a short hint takes one row", miniWrap("Playing", 158, 2, out) == 1 && !strcmp(out[0], "Playing"));
    check("the longest takes two", miniWrap(longest, 158, 2, out) == 2);
    strcat(strcat(strcpy(back, out[0]), " "), out[1]);
    check("and loses nothing", !strcmp(back, longest));
    miniWrap(longest, 158, 1, out);
    check("three dots where there is one row", strlen(out[0]) > 30 && !strcmp(out[0] + strlen(out[0]) - 3, "..."));
    for (n = 0; n < WRAP_TEXT; n++)             /* every length, every width, words of every size */
        for (w = 12; w < 200; w++)
            for (rows = 1; rows < 3; rows++) {
                for (r = 0; r < n; r++)
                    text[r] = (char)(r % (n % 11 + 3) == n % 11 + 2 ? ' ' : 'A' + r % 26);
                text[n] = 0;
                r = miniWrap(text, w, rows, out);
                whole = miniLength(text) <= w;
                check("it fits", r >= 1 && r <= rows && miniLength(out[0]) <= w && (r < 2 || miniLength(out[1]) <= w));
                check("whole if possible", !whole || (r == 1 && !strcmp(out[0], text)));
                check("a sign if not", whole || r == 2 || strstr(out[0], "..."));
            }
}

int main(void)
{
    lists();
    hints();
    printf("%s: %d checks, %d failures\n", failures ? "FAIL" : "PASS", checks, failures);
    return failures != 0;
}
