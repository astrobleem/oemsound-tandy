#ifndef MIDISYN_H
#define MIDISYN_H
/* SPDX-License-Identifier: MIT
   Copyright (c) 2026 OpenAI, for the published driver this comes from;
   Copyright (c) 2026 Windows XT contributors, for the changes.
   The MIDI synthesizer of the Studio kit: the voices, curves and rules of
   experimental/WINLIB30/SOURCE/MIDISYN.C and INSTR.C, arranged so that an 8088
   only computes what has changed. The sound states are the same, bit for bit.

   One song plays on up to two sets of voices. Set 0 may use the PC speaker for
   low notes, set 1 folds them up into the three tone channels and is what the
   clock falls back to while something else owns the speaker. Everything that
   belongs to a MIDI channel is kept once and shared. */
#include "LTPBASE.H"
#define MS_BANK_DEFAULT 0
#define MS_BANK_CHAMBER 1
#define MS_BANK_STAGE 2
#define MS_BANK_REFERENCE 3
#define MS_SPEAKER 1            /* low notes and overflow go to the speaker */
#define MS_FOLD    2            /* low notes move up an octave or more */
typedef struct {
    LTP_U32 began;              /* step of the note-on */
    LTP_U16 note;               /* sounding pitch, 0 when free */
    LTP_U16 key;                /* key as played */
    LTP_U16 channel, age;
    LTP_U16 period;             /* of the note */
    LTP_U16 p;                  /* as sent, with bend and vibrato */
    const LTP_U8 *curve;        /* sixteen attenuations, 15 ends the note */
    LTP_U8 velocity;            /* attenuation of the note-on */
    LTP_U8 base;                /* curve and velocity */
    LTP_U8 volume;              /* as sent, with the channel's gain */
    LTP_U8 released;            /* key is up, pedal is down */
    LTP_U8 sways;               /* pad, reed and lead can have vibrato */
    LTP_U8 changed, steady;     /* compute again; stays as it is */
    LTP_U8 spare;
} MSVOICE;
typedef struct {
    MSVOICE voice[4];           /* three tones and the noise */
    LTP_U16 counter, mode;
    LTP_U16 speakerNote, speakerChannel, speakerBase, speakerDivisor;
    LTP_U16 speakerFallback, speakerReleased;
} MSSET;
extern MSSET msSet[2];
extern LTP_U16 msNoise;
/* Set by whatever makes a set sound different; the caller clears it. */
extern LTP_U16 msNews;
void MSReset(LTP_U16 sets, LTP_U16 firstMode);
void MSFlags(LTP_U16 flags);
LTP_U16 MSBank(LTP_U16 bank);
LTP_U32 MSStep(LTP_U32 ms);
void MSRender(LTP_U32 step);
/* The message must have passed MSValidMessage(message, 1). Render before and
   after a group of messages that belong to the same moment. */
void MSApply(LTP_U32 step, LTP_U16 status, LTP_U16 a, LTP_U16 b);
#endif
