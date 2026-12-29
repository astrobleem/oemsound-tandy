/* SPDX-License-Identifier: MIT
   Copyright (c) 2026 OpenAI, for the published driver this comes from;
   Copyright (c) 2026 Windows XT contributors, for the changes.
   Plays the open MIDI file: from its events straight to sound states. */
WORD SongStart(void);
WORD SongBank(WORD bank);
WORD SongPump(void);            /* 1 playing, 0 at the end, 2 failed */
WORD SongRest(void);            /* ms until it is worth calling again */
WORD SongMore(void);            /* a slice for the reserve; 0 when it is full */
WORD SongStop(void);
WORD SongPause(void);
WORD SongResume(void);
DWORD SongPosition(void);       /* asks the clock */
extern DWORD songPlayed;      /* as of the last call */
WORD SongDebug(WORD what);
/* In MCITNDY.C: the song's block of memory, if it is in one. */
void SongLock(void);
void SongUnlock(void);
