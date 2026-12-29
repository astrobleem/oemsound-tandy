/* TESTDISK.H: a disk without any room, for the self-tests of everything that saves. */
static char hogFile[] = "C:\\HOG.$$$";

/* One big file takes all that is free. 1 if not even one more byte can be written. */
static int fillDisk(void)
{
    HFILE f = _lcreat(hogFile, 0);
    LONG size = 0, step;
    int n;

    if (f == HFILE_ERROR)
        return 0;
    for (step = 0x1000000L; step >= 512L; step /= 2)
        for (;;) {
            _llseek(f, size + step, 0);
            _lwrite(f, "", 0);                  /* DOS makes the file end here, if it can */
            if (_llseek(f, 0L, 2) <= size)
                break;
            size = _llseek(f, 0L, 2);
        }
    _lclose(f);
    f = _lcreat("C:\\PROBE.$$$", 0);
    n = f == HFILE_ERROR ? 0 : (int)_lwrite(f, "x", 1);
    if (f != HFILE_ERROR)
        _lclose(f);
    remove("C:\\PROBE.$$$");
    return size > 0L && n != 1;
}

static void freeDisk(void)
{
    remove(hogFile);
}

/* Length and contents of a file in one number, 0 if there is none */
static DWORD fileSum(char *path)
{
    static char part[64];
    HFILE f = _lopen(path, OF_READ);
    DWORD sum = 1;
    int i, n;

    if (f == HFILE_ERROR)
        return 0;
    while ((n = (int)_lread(f, part, sizeof part)) > 0)
        for (i = 0; i < n; i++)
            sum = sum * 31 + (BYTE)part[i] + 1;
    _lclose(f);
    return sum;
}
