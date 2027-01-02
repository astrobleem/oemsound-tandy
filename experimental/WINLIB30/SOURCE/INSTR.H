#ifndef TANDY_INSTR_H
#define TANDY_INSTR_H
#include "LTPBASE.H"
/* Original compact PSG presets. */
typedef struct {
    LTP_U32 began;
    LTP_U16 period;
    LTP_U8 velocity,preset,modulation,bank;
} TVOICE;
/* The Stage bank uses its own compact preset map; banks 0/1 retain the
 * legacy eight melodic presets and Default percussion. */
#define INST_BANK_STAGE 2
#define INST_BANK_REFERENCE 3
unsigned InstStagePreset(unsigned program);
/* High bits: preset; low three bits: native SN76489 noise control. */
unsigned InstStageDrum(unsigned note);
unsigned InstReferencePreset(unsigned program);
unsigned InstReferenceDrum(unsigned note);
void InstStart(TVOICE *,unsigned,unsigned,unsigned,LTP_U32);
int InstRead(TVOICE *,LTP_U32,LTP_U16,LTP_U16 *,LTP_U16 *);

#endif
