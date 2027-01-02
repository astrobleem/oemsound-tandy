/* Studio's fixed-size voice cache uses the canonical bank contours. */
#ifndef STBANK_H
#define STBANK_H
#include "LTPBASE.H"
unsigned InstStagePreset(unsigned program);
unsigned InstStageDrum(unsigned note);
unsigned InstReferencePreset(unsigned program);
unsigned InstReferenceDrum(unsigned note);
const LTP_U8 *StudioCurve(unsigned bank,unsigned preset,unsigned *packed,unsigned *sways);
#endif
