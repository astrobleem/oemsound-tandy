/* SPDX-License-Identifier: MIT
   Copyright (c) 2026 OpenAI, for the published driver this comes from;
   Copyright (c) 2026 Windows XT contributors, for the changes.
   Reader for Standard MIDI Files, formats 0 and 1, for an 8088. It accepts,
   refuses and times files exactly like experimental/WINLIB30/SOURCE/SMF.C, but
   reads from one block of memory if there is room and does its long arithmetic
   only when the time moves. */
#ifndef STUDIO_SMF_H
#define STUDIO_SMF_H
typedef unsigned long SMF_ULONG;
#define SMF_MAX_FILE   1048576UL
#define SMF_MAX_TRACKS 16U
#define SMF_MAX_EVENTS 65000U
#define SMF_WINDOW     64U          /* bytes per track without a block of memory */
#define SMF_MAX_US     3600000000UL
typedef struct {
    SMF_ULONG ms;                   /* whole ms since the start */
    unsigned status, data1, data2;  /* status with its channel */
} SMF_EVENT;
/* Copy n bytes at a file offset to dst and return how many it were. */
typedef unsigned (*SMF_READ)(SMF_ULONG offset, unsigned char far *dst, unsigned n);
typedef int (*SMF_ADMIT)(const SMF_EVENT *event);
#define SMF_OPEN_REJECTED (-1)
/* Checks the whole file and measures it. memory is on a paragraph boundary and
   holds the complete file if piece is 0; otherwise there is room for a piece
   of every one of SMF_MAX_TRACKS tracks. Without it (0) small ones do. In a
   song so crowded that too much might happen in one ms, every event also goes
   to admit, which can refuse the file. 1 is success, 0 a broken file. */
int smf_open(SMF_READ read, unsigned char far *memory, unsigned piece, SMF_ULONG size, SMF_ADMIT admit);
/* The block has moved or is locked again. */
void smf_memory(unsigned char far *memory);
int smf_next(SMF_EVENT *event);     /* 1 event, 0 end, -1 error */
int smf_rewind(void);
void smf_close(void);
const char *smf_error(void);
SMF_ULONG smf_duration_ms(void);
unsigned smf_event_count(void);
#endif
