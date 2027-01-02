/* Reuse the canonical instrument tables and maps verbatim. The optimized
 * Studio renderer keeps its existing raw sixteen-step voice pointer.
 * The caller expands only packed Reference rows into a per-voice cache. */
#include "INSTR.C"
#include "STBANK.H"
const LTP_U8 *StudioCurve(unsigned bank,unsigned preset,unsigned *packed,unsigned *sways)
{
    *packed=0;
    *sways=preset==ST_PAD||preset==ST_CHOIR||preset==ST_REED||preset==ST_SQUARE||preset==ST_LEAD||preset==ST_BASSLEAD||
        (bank==INST_BANK_REFERENCE&&(preset==REF_STRINGS||preset==REF_PAD||
        (preset>=REF_COUNT+gm168prog[40]&&preset<=REF_COUNT+gm168prog[95])));
    if (preset<ST_COUNT) return stageCurve[preset];
    if (bank==INST_BANK_REFERENCE && preset<REF_COUNT) return referenceCurve[preset-ST_COUNT];
    if (bank==INST_BANK_REFERENCE && preset<REF_COUNT+168U) {
        *packed=1;return gm168curve[preset-REF_COUNT];
    }
    return stageCurve[ST_HIT]; /* maps cannot produce an out-of-range row */
}
